#include "GvfsMtpService.hpp"

#include "../core/AsyncProcess.hpp"
#include "../core/Message.hpp"
#include "../core/Util.hpp"

#include "qcoreapplication.h"
#include "qpointer.h"
#include "qtimer.h"

#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <format>
#include <memory>
#include <unordered_map>

namespace loaf {
    namespace {

        constexpr int    kGioListTimeoutMs    = 3000;
        constexpr int    kGioMountTimeoutMs   = 15000;
        constexpr int    kGioUnmountTimeoutMs = 10000;
        constexpr int    kMountProbeRetries   = 5;
        constexpr int    kMountProbeDelayMs   = 100;

        std::string_view trimView(std::string_view s) {
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0)
                s.remove_prefix(1);
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0)
                s.remove_suffix(1);
            return s;
        }

        std::string percentDecodeLoose(std::string_view input) {
            const auto hexNibble = [](char ch) -> int {
                if (ch >= '0' && ch <= '9')
                    return ch - '0';
                if (ch >= 'a' && ch <= 'f')
                    return 10 + (ch - 'a');
                if (ch >= 'A' && ch <= 'F')
                    return 10 + (ch - 'A');
                return -1;
            };
            std::string out;
            out.reserve(input.size());
            for (std::size_t i = 0; i < input.size(); ++i) {
                if (input[i] == '%' && i + 2 < input.size()) {
                    const int hi = hexNibble(input[i + 1]);
                    const int lo = hexNibble(input[i + 2]);
                    if (hi >= 0 && lo >= 0) {
                        out.push_back(static_cast<char>((hi << 4) | lo));
                        i += 2;
                        continue;
                    }
                }
                out.push_back(input[i]);
            }
            return out;
        }

        std::string normalizeMtpUri(std::string_view uri) {
            const auto parsed = CGvfsMtpService::extractSchemeAndHost(uri);
            if (!parsed)
                return std::string(trimView(uri));
            return std::format("{}://{}/", parsed->first, parsed->second);
        }

        std::string stripQuotes(std::string_view s) {
            s = trimView(s);
            if (s.size() >= 2 && ((s.front() == '\'' && s.back() == '\'') || (s.front() == '"' && s.back() == '"'))) {
                s.remove_prefix(1);
                s.remove_suffix(1);
            }
            return std::string(s);
        }

        std::size_t leadingIndent(std::string_view line) {
            std::size_t n = 0;
            while (n < line.size() && (line[n] == ' ' || line[n] == '\t'))
                ++n;
            return n;
        }

        std::string friendlyNameFromHost(std::string_view host) {
            std::string decoded = percentDecodeLoose(host);
            std::ranges::replace(decoded, '_', ' ');
            const std::string trimmed = trimCopy(decoded);
            return trimmed.empty() ? std::string("MTP Device") : trimmed;
        }

        void mergeDevice(std::vector<SGvfsMtpDevice>& out, std::unordered_map<std::string, std::size_t>& indexByUri, SGvfsMtpDevice candidate) {
            if (!CGvfsMtpService::isGvfsMtpUri(candidate.activationRoot))
                return;
            const auto parsed = CGvfsMtpService::extractSchemeAndHost(candidate.activationRoot);
            if (!parsed)
                return;
            candidate.scheme         = parsed->first;
            candidate.activationRoot = std::format("{}://{}/", parsed->first, parsed->second);
            if (candidate.name.empty())
                candidate.name = friendlyNameFromHost(parsed->second);

            const std::string key = toLowerCopy(candidate.activationRoot);
            if (const auto it = indexByUri.find(key); it != indexByUri.end()) {
                SGvfsMtpDevice& existing = out[it->second];
                if (existing.name.empty() && !candidate.name.empty())
                    existing.name = candidate.name;
                if (existing.unixDevice.empty() && !candidate.unixDevice.empty())
                    existing.unixDevice = candidate.unixDevice;
                if (existing.mountPoint.empty() && !candidate.mountPoint.empty())
                    existing.mountPoint = candidate.mountPoint;
                existing.isMounted = existing.isMounted || candidate.isMounted;
                return;
            }
            indexByUri.emplace(key, out.size());
            out.push_back(std::move(candidate));
        }

        std::vector<SGvfsMtpDevice> collectGvfsMtpDevices(std::string_view gioStdout, const std::filesystem::path& gdir) {
            std::vector<SGvfsMtpDevice>                  devices;
            std::unordered_map<std::string, std::size_t> indexByUri;

            if (!gioStdout.empty()) {
                for (SGvfsMtpDevice& dev : CGvfsMtpService::parseGioMountList(gioStdout)) {
                    if (const auto mp = CGvfsMtpService::findMountPoint(dev.activationRoot, gdir)) {
                        dev.mountPoint = mp->string();
                        dev.isMounted  = true;
                    } else {
                        dev.mountPoint.clear();
                        dev.isMounted = false;
                    }
                    mergeDevice(devices, indexByUri, std::move(dev));
                }
            }

            // Also surface any already-mounted GVfs MTP/PTP directories even if gio volume listing omitted them.
            std::error_code ec;
            if (std::filesystem::is_directory(gdir, ec)) {
                for (const auto& entry : std::filesystem::directory_iterator(gdir, ec)) {
                    if (ec)
                        break;
                    const std::string fname = entry.path().filename().string();
                    std::string       scheme;
                    std::string_view  host;
                    if (fname.starts_with("mtp:host=")) {
                        scheme = "mtp";
                        host   = std::string_view(fname).substr(9);
                    } else if (fname.starts_with("gphoto2:host=")) {
                        scheme = "gphoto2";
                        host   = std::string_view(fname).substr(13);
                    } else {
                        continue;
                    }
                    if (host.empty())
                        continue;
                    SGvfsMtpDevice dev;
                    dev.name           = friendlyNameFromHost(host);
                    dev.activationRoot = std::format("{}://{}/", scheme, host);
                    dev.mountPoint     = entry.path().string();
                    dev.scheme         = scheme;
                    dev.isMounted      = true;
                    mergeDevice(devices, indexByUri, std::move(dev));
                }
            }

            return devices;
        }

        void probeMountPointAsync(std::string uri, int remainingRetries, std::move_only_function<void(TResult<std::string>)> onFinished) {
            if (const auto mp = CGvfsMtpService::findMountPoint(uri)) {
                if (onFinished)
                    onFinished(mp->string());
                return;
            }
            if (remainingRetries <= 0 || QCoreApplication::instance() == nullptr) {
                if (onFinished)
                    onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorMtpNoMountpoint).toJsonString())));
                return;
            }
            auto                       cb = std::make_shared<std::move_only_function<void(TResult<std::string>)>>(std::move(onFinished));
            QPointer<QCoreApplication> guard(QCoreApplication::instance());
            QTimer::singleShot(kMountProbeDelayMs, QCoreApplication::instance(), [guard, uri = std::move(uri), remainingRetries, cb = std::move(cb)]() mutable {
                if (!guard)
                    return;
                probeMountPointAsync(std::move(uri), remainingRetries - 1, std::move(*cb));
            });
        }

    } // namespace

    bool CGvfsMtpService::isGvfsMtpUri(std::string_view uri) {
        uri = trimView(uri);
        if (uri.starts_with("mtp://"))
            return !uri.starts_with("mtp://loaf/") && uri != "mtp://loaf";
        return uri.starts_with("gphoto2://");
    }

    std::optional<std::pair<std::string, std::string>> CGvfsMtpService::extractSchemeAndHost(std::string_view uri) {
        uri = trimView(uri);
        std::string_view scheme;
        std::string_view rest;
        if (uri.starts_with("mtp://")) {
            if (uri.starts_with("mtp://loaf/") || uri == "mtp://loaf")
                return std::nullopt;
            scheme = "mtp";
            rest   = uri.substr(6);
        } else if (uri.starts_with("gphoto2://")) {
            scheme = "gphoto2";
            rest   = uri.substr(10);
        } else {
            return std::nullopt;
        }
        const std::size_t      slash = rest.find('/');
        const std::string_view host  = (slash == std::string_view::npos) ? rest : rest.substr(0, slash);
        if (host.empty())
            return std::nullopt;
        return std::make_pair(std::string(scheme), std::string(host));
    }

    std::vector<SGvfsMtpDevice> CGvfsMtpService::parseGioMountList(std::string_view output) {
        std::vector<SGvfsMtpDevice>                  out;
        std::unordered_map<std::string, std::size_t> indexByUri;

        bool                                         inVolume      = false;
        std::size_t                                  volumeIndent  = 0;
        bool                                         inMount       = false;
        bool                                         mountInVolume = false;
        SGvfsMtpDevice                               currentVolume;
        SGvfsMtpDevice                               currentMount;

        const auto                                   flushVolume = [&]() {
            if (!inVolume)
                return;
            mergeDevice(out, indexByUri, std::move(currentVolume));
            currentVolume = SGvfsMtpDevice{};
            inVolume      = false;
        };

        const auto flushMount = [&]() {
            if (!inMount)
                return;
            if (mountInVolume && inVolume) {
                if (currentVolume.activationRoot.empty() && !currentMount.activationRoot.empty())
                    currentVolume.activationRoot = currentMount.activationRoot;
                if (currentVolume.name.empty() && !currentMount.name.empty())
                    currentVolume.name = currentMount.name;
                currentVolume.isMounted = true;
            } else {
                currentMount.isMounted = true;
                mergeDevice(out, indexByUri, std::move(currentMount));
            }
            currentMount  = SGvfsMtpDevice{};
            inMount       = false;
            mountInVolume = false;
        };

        std::size_t pos = 0;
        while (pos < output.size()) {
            const std::size_t nl      = output.find('\n', pos);
            std::string_view  rawLine = (nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos);
            pos                       = (nl == std::string_view::npos) ? output.size() : nl + 1;
            while (!rawLine.empty() && rawLine.back() == '\r')
                rawLine.remove_suffix(1);

            const std::size_t      indent = leadingIndent(rawLine);
            const std::string_view line   = trimView(rawLine);
            if (line.empty())
                continue;

            if (line.starts_with("Drive(")) {
                flushMount();
                flushVolume();
                continue;
            }

            if (line.starts_with("Volume(")) {
                flushMount();
                flushVolume();
                inVolume     = true;
                volumeIndent = indent;
                if (const std::size_t colon = line.find("): "); colon != std::string_view::npos)
                    currentVolume.name = std::string(trimView(line.substr(colon + 3)));
                continue;
            }

            if (line.starts_with("Mount(")) {
                flushMount();
                if (inVolume && indent <= volumeIndent)
                    flushVolume();
                inMount                = true;
                mountInVolume          = inVolume && indent > volumeIndent;
                currentMount           = SGvfsMtpDevice{};
                currentMount.isMounted = true;
                if (const std::size_t colon = line.find("): "); colon != std::string_view::npos) {
                    const std::string_view rest = trimView(line.substr(colon + 3));
                    if (const std::size_t arrow = rest.find(" -> "); arrow != std::string_view::npos) {
                        currentMount.name           = std::string(trimView(rest.substr(0, arrow)));
                        currentMount.activationRoot = std::string(trimView(rest.substr(arrow + 4)));
                    } else {
                        currentMount.name = std::string(rest);
                    }
                }
                continue;
            }

            if (inMount) {
                if (line.starts_with("default_location=")) {
                    const std::string_view loc = trimView(line.substr(17));
                    if (!loc.empty())
                        currentMount.activationRoot = std::string(loc);
                }
                continue;
            }

            if (inVolume) {
                if (line.starts_with("activation_root=")) {
                    currentVolume.activationRoot = std::string(trimView(line.substr(16)));
                } else if (line.starts_with("unix-device:")) {
                    currentVolume.unixDevice = stripQuotes(line.substr(12));
                }
            }
        }

        flushMount();
        flushVolume();
        return out;
    }

    bool CGvfsMtpService::matchGvfsMountDir(std::string_view dirName, std::string_view uri) {
        const auto parsed = extractSchemeAndHost(uri);
        if (!parsed)
            return false;
        const std::string prefix = parsed->first + ":host=";
        if (!dirName.starts_with(prefix))
            return false;
        std::string_view dirHost = dirName.substr(prefix.size());
        if (const std::size_t comma = dirHost.find(','); comma != std::string_view::npos) {
            // Preserve commas inside bracketed USB addresses like "[usb:001,012]" or "%5Busb%3A001%2C012%5D".
            const std::size_t openBracket  = dirHost.find('[');
            const std::size_t closeBracket = dirHost.find(']');
            if (openBracket == std::string_view::npos || closeBracket == std::string_view::npos || comma > closeBracket)
                dirHost = dirHost.substr(0, comma);
        }
        if (dirHost == parsed->second)
            return true;
        return percentDecodeLoose(dirHost) == percentDecodeLoose(parsed->second);
    }

    std::filesystem::path CGvfsMtpService::gvfsRootDir() {
        if (const char* rt = std::getenv("XDG_RUNTIME_DIR"); rt != nullptr && rt[0] != '\0')
            return std::filesystem::path(rt) / "gvfs";
        return std::filesystem::path(std::format("/run/user/{}", ::getuid())) / "gvfs";
    }

    std::optional<std::filesystem::path> CGvfsMtpService::findMountPoint(std::string_view uri, const std::filesystem::path& gvfsRoot) {
        if (!isGvfsMtpUri(uri))
            return std::nullopt;
        std::error_code ec;
        if (!std::filesystem::is_directory(gvfsRoot, ec))
            return std::nullopt;
        for (const auto& entry : std::filesystem::directory_iterator(gvfsRoot, ec)) {
            if (ec)
                break;
            if (matchGvfsMountDir(entry.path().filename().string(), uri))
                return entry.path();
        }
        return std::nullopt;
    }

    std::optional<std::filesystem::path> CGvfsMtpService::findMountPoint(std::string_view uri) {
        return findMountPoint(uri, gvfsRootDir());
    }

    std::vector<SGvfsMtpDevice> CGvfsMtpService::listDevices() {
        const auto  gdir = gvfsRootDir();
        std::string gioStdout;
        if (const auto gio = which("gio")) {
            const auto res = runCapture(QString::fromStdString(gio->string()), {QStringLiteral("mount"), QStringLiteral("-li")}, std::nullopt, kGioListTimeoutMs, true);
            if (res.ok)
                gioStdout = res.stdoutText;
        }
        return collectGvfsMtpDevices(gioStdout, gdir);
    }

    void CGvfsMtpService::startListDevices(std::move_only_function<void(std::vector<SGvfsMtpDevice>)> onFinished) {
        const auto gdir = gvfsRootDir();
        const auto gio  = which("gio");
        if (!gio || QCoreApplication::instance() == nullptr) {
            runBulk([gdir, onFinished = std::move(onFinished)]() mutable {
                if (onFinished)
                    onFinished(collectGvfsMtpDevices({}, gdir));
            });
            return;
        }
        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(gio->string());
        spec.args      = {QStringLiteral("mount"), QStringLiteral("-li")};
        spec.timeoutMs = kGioListTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [gdir, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            runBulk([gdir, out = res.ok ? std::move(res.stdoutText) : std::string{}, onFinished = std::move(onFinished)]() mutable {
                if (onFinished)
                    onFinished(collectGvfsMtpDevices(out, gdir));
            });
        });
    }

    TResult<std::string> CGvfsMtpService::mount(std::string_view uri) {
        if (!isGvfsMtpUri(uri))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::MtpErrorInvalidUrl).toJsonString()));
        const std::string normalized = normalizeMtpUri(uri);
        if (const auto existing = findMountPoint(normalized))
            return existing->string();
        const auto gio = which("gio");
        if (!gio)
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString()));

        const auto res = runCapture(QString::fromStdString(gio->string()), {QStringLiteral("mount"), QString::fromStdString(normalized)}, std::nullopt, kGioMountTimeoutMs, true);
        if (const auto mp = findMountPoint(normalized))
            return mp->string();
        if (!res.ok) {
            const std::string err = trimCopy(res.stderrText);
            return std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::DriveErrorMtpMountFailed).toJsonString() : SMessage::raw(err).toJsonString()));
        }
        return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorMtpNoMountpoint).toJsonString()));
    }

    TResult<void> CGvfsMtpService::unmount(std::string_view target) {
        if (target.empty())
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::MtpErrorInvalidUrl).toJsonString()));
        const auto gio = which("gio");
        if (!gio)
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString()));

        std::string unmountArg(target);
        if (isGvfsMtpUri(target)) {
            if (const auto mp = findMountPoint(target))
                unmountArg = mp->string();
        }
        const auto res = runCapture(QString::fromStdString(gio->string()), {QStringLiteral("mount"), QStringLiteral("-u"), QString::fromStdString(unmountArg)}, std::nullopt,
                                    kGioUnmountTimeoutMs, true);
        if (!res.ok) {
            const std::string err = trimCopy(res.stderrText);
            return std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::DriveErrorMtpUnmountFailed).toJsonString() : SMessage::raw(err).toJsonString()));
        }
        return {};
    }

    void CGvfsMtpService::startMount(std::string uri, std::move_only_function<void(TResult<std::string>)> onFinished) {
        if (!isGvfsMtpUri(uri)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::MtpErrorInvalidUrl).toJsonString())));
            return;
        }
        const std::string normalized = normalizeMtpUri(uri);
        if (const auto existing = findMountPoint(normalized)) {
            if (onFinished)
                onFinished(existing->string());
            return;
        }
        const auto gio = which("gio");
        if (!gio) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString())));
            return;
        }
        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(gio->string());
        spec.args      = {QStringLiteral("mount"), QString::fromStdString(normalized)};
        spec.timeoutMs = kGioMountTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [normalized, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (const auto mp = findMountPoint(normalized)) {
                if (onFinished)
                    onFinished(mp->string());
                return;
            }
            if (!res.ok) {
                const std::string err = trimCopy(res.stderrText);
                if (onFinished)
                    onFinished(std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::DriveErrorMtpMountFailed).toJsonString() : SMessage::raw(err).toJsonString())));
                return;
            }
            probeMountPointAsync(normalized, kMountProbeRetries, std::move(onFinished));
        });
    }

    void CGvfsMtpService::startUnmount(std::string target, std::move_only_function<void(TResult<void>)> onFinished) {
        if (target.empty()) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::MtpErrorInvalidUrl).toJsonString())));
            return;
        }
        const auto gio = which("gio");
        if (!gio) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString())));
            return;
        }
        std::string unmountArg = std::move(target);
        if (isGvfsMtpUri(unmountArg)) {
            if (const auto mp = findMountPoint(unmountArg))
                unmountArg = mp->string();
        }
        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(gio->string());
        spec.args      = {QStringLiteral("mount"), QStringLiteral("-u"), QString::fromStdString(unmountArg)};
        spec.timeoutMs = kGioUnmountTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            if (!res.ok) {
                const std::string err = trimCopy(res.stderrText);
                onFinished(std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::DriveErrorMtpUnmountFailed).toJsonString() : SMessage::raw(err).toJsonString())));
                return;
            }
            onFinished({});
        });
    }

} // namespace loaf
