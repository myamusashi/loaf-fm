#include "Service.hpp"

#include "../../core/Util.hpp"
#include "../../fs/file/Classifier.hpp"
#include "../mtp/KmtpClient.hpp"

#include "qdatetime.h"
#include "qstring.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>
#include <unordered_set>

namespace loaf {
    namespace {

        std::optional<std::uint64_t> parseU64(std::string_view sv) {
            if (sv.empty())
                return std::nullopt;
            std::uint64_t val    = 0;
            const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
            if (ec != std::errc{} || ptr != sv.data() + sv.size())
                return std::nullopt;
            return val;
        }

        bool looksLikeIsoDate(std::string_view sv) {
            return sv.size() == 10 && sv[4] == '-' && sv[7] == '-' && std::isdigit(static_cast<unsigned char>(sv[0])) != 0;
        }

        bool looksLikeTime(std::string_view sv) {
            return sv.size() >= 5 && sv[2] == ':' && std::isdigit(static_cast<unsigned char>(sv[0])) != 0;
        }

        bool looksLikeTzOffset(std::string_view sv) {
            return sv.size() == 5 && (sv[0] == '+' || sv[0] == '-') && std::isdigit(static_cast<unsigned char>(sv[1])) != 0;
        }

        std::int64_t parseIsoDateTime(std::string_view dateTok, std::string_view timeTok, std::string_view tzTok) {
            // Strip fractional nanoseconds if present (e.g. "09:30:12.123456789" -> "09:30:12").
            if (const std::size_t dot = timeTok.find('.'); dot != std::string_view::npos)
                timeTok = timeTok.substr(0, dot);
            std::string timeStr(timeTok);
            if (timeStr.size() == 5)
                timeStr += ":00";
            std::string iso = std::format("{}T{}", dateTok, timeStr);
            if (tzTok.size() == 5 && (tzTok[0] == '+' || tzTok[0] == '-'))
                iso += std::format("{}:{}", tzTok.substr(0, 3), tzTok.substr(3, 2));
            const QDateTime dt = QDateTime::fromString(QString::fromStdString(iso), Qt::ISODate);
            return dt.isValid() ? static_cast<std::int64_t>(dt.toSecsSinceEpoch()) : 0LL;
        }

        std::string encodeRemotePath(std::string_view path) {
            if (path.empty() || path == "/")
                return "/";
            std::string out;
            std::size_t pos = 0;
            while (pos < path.size()) {
                if (path[pos] == '/') {
                    ++pos;
                    continue;
                }
                std::size_t slash = path.find('/', pos);
                if (slash == std::string_view::npos)
                    slash = path.size();
                out.push_back('/');
                out += CMtpService::percentEncode(path.substr(pos, slash - pos));
                pos = slash;
            }
            return out.empty() ? std::string("/") : out;
        }

    } // namespace

    std::optional<SAdbLocation> SAdbLocation::parse(std::string_view input) {
        if (!input.starts_with("adb://"))
            return std::nullopt;
        std::string_view rest = input.substr(6);
        if (rest.empty() || rest.find('?') != std::string_view::npos || rest.find('#') != std::string_view::npos || rest.find('\0') != std::string_view::npos)
            return std::nullopt;

        const std::size_t      slash     = rest.find('/');
        const std::string_view rawSerial = (slash == std::string_view::npos) ? rest : rest.substr(0, slash);
        const auto             serial    = CMtpService::percentDecode(rawSerial);
        if (!serial || !CAdbService::isValidSerial(*serial))
            return std::nullopt;

        if (slash == std::string_view::npos)
            return SAdbLocation{*serial, "/"};

        const std::string_view   rawPath = rest.substr(slash + 1);
        std::vector<std::string> segments;
        std::size_t              start = 0;
        while (start < rawPath.size()) {
            std::size_t next = rawPath.find('/', start);
            if (next == std::string_view::npos)
                next = rawPath.size();
            const std::string_view part = rawPath.substr(start, next - start);
            if (!part.empty()) {
                const auto decoded = CMtpService::percentDecode(part);
                if (!decoded || !isValidPathComponent(*decoded))
                    return std::nullopt;
                segments.push_back(*decoded);
            }
            start = (next == rawPath.size()) ? rawPath.size() : next + 1;
        }

        std::string normPath;
        if (segments.empty()) {
            normPath = "/";
        } else {
            for (const std::string& seg : segments) {
                normPath.push_back('/');
                normPath += seg;
            }
        }
        return SAdbLocation{*serial, std::move(normPath)};
    }

    std::string SAdbLocation::url() const {
        return std::format("adb://{}{}", CMtpService::percentEncode(serial), encodeRemotePath(path));
    }

    std::string SAdbLocation::rootUrl() const {
        return std::format("adb://{}/", CMtpService::percentEncode(serial));
    }

    bool SAdbLocation::isRoot() const {
        return path.empty() || path == "/";
    }

    std::optional<SAdbLocation> SAdbLocation::parent() const {
        if (isRoot())
            return std::nullopt;
        const std::size_t slash = path.rfind('/');
        if (slash == std::string::npos || slash == 0)
            return SAdbLocation{serial, "/"};
        return SAdbLocation{serial, path.substr(0, slash)};
    }

    std::optional<SAdbLocation> SAdbLocation::child(std::string_view name) const {
        if (!isValidPathComponent(name))
            return std::nullopt;
        if (isRoot())
            return SAdbLocation{serial, std::format("/{}", name)};
        return SAdbLocation{serial, std::format("{}/{}", path, name)};
    }

    std::string SAdbLocation::title() const {
        if (isRoot())
            return serial;
        const std::size_t slash = path.rfind('/');
        return (slash == std::string::npos) ? path : path.substr(slash + 1);
    }

    std::vector<std::pair<std::string, std::string>> SAdbLocation::breadcrumbs() const {
        std::vector<std::pair<std::string, std::string>> crumbs;
        crumbs.emplace_back(serial, rootUrl());
        if (isRoot())
            return crumbs;
        SAdbLocation acc{serial, "/"};
        std::size_t  pos = 1;
        while (pos < path.size()) {
            std::size_t slash = path.find('/', pos);
            if (slash == std::string_view::npos)
                slash = path.size();
            const std::string part = path.substr(pos, slash - pos);
            if (!part.empty()) {
                if (const auto next = acc.child(part)) {
                    acc = *next;
                    crumbs.emplace_back(part, acc.url());
                }
            }
            pos = (slash == path.size()) ? path.size() : slash + 1;
        }
        return crumbs;
    }

    std::string SAdbDevice::displayName() const {
        std::string base = model.empty() ? serial : model;
        std::ranges::replace(base, '_', ' ');
        base = trimCopy(base);
        if (base.empty())
            base = serial;
        if (!isReady() && !state.empty())
            return std::format("{} (ADB · {})", base, state);
        return std::format("{} (ADB)", base);
    }

    std::string SAdbDevice::defaultEntryUrl() const {
        const SAdbLocation loc{serial, "/sdcard"};
        return loc.url();
    }

    bool CAdbService::isAdbUri(std::string_view input) {
        return input.starts_with("adb://");
    }

    bool CAdbService::isValidSerial(std::string_view serial) {
        if (serial.empty() || serial.size() > 128)
            return false;
        for (const char ch : serial) {
            const auto b = static_cast<unsigned char>(ch);
            if (std::isalnum(b) == 0 && ch != '.' && ch != '-' && ch != '_' && ch != ':' && ch != '+')
                return false;
        }
        return true;
    }

    std::optional<std::string> CAdbService::shellQuote(std::string_view arg) {
        if (arg.find('\0') != std::string_view::npos)
            return std::nullopt;
        std::string out;
        out.reserve(arg.size() + 2);
        out.push_back('\'');
        for (const char ch : arg) {
            if (ch == '\'')
                out += "'\\''";
            else
                out.push_back(ch);
        }
        out.push_back('\'');
        return out;
    }

    std::vector<SAdbDevice> CAdbService::parseDevicesOutput(std::string_view output) {
        std::vector<SAdbDevice> out;
        std::size_t             pos = 0;
        while (pos < output.size()) {
            const std::size_t nl   = output.find('\n', pos);
            std::string_view  line = trimView((nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos));
            pos                    = (nl == std::string_view::npos) ? output.size() : nl + 1;
            if (line.empty() || line.starts_with("List of devices") || line.starts_with("* daemon"))
                continue;
            std::string_view       rest   = line;
            const std::string_view serial = nextSpaceToken(rest);
            const std::string_view state  = nextSpaceToken(rest);
            if (!isValidSerial(serial) || state.empty())
                continue;
            SAdbDevice dev;
            dev.serial = std::string(serial);
            dev.state  = std::string(state);
            while (!rest.empty()) {
                const std::string_view tok = nextSpaceToken(rest);
                if (tok.empty())
                    break;
                if (tok.starts_with("model:"))
                    dev.model = std::string(tok.substr(6));
                else if (tok.starts_with("product:"))
                    dev.product = std::string(tok.substr(8));
                else if (tok.starts_with("transport_id:"))
                    dev.transportId = std::string(tok.substr(13));
            }
            out.push_back(std::move(dev));
        }
        return out;
    }

    std::optional<std::pair<std::uint64_t, std::uint64_t>> CAdbService::parseDfOutput(std::string_view output) {
        std::size_t pos       = 0;
        bool        sawHeader = false;
        while (pos < output.size()) {
            const std::size_t nl   = output.find('\n', pos);
            std::string_view  line = trimView((nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos));
            pos                    = (nl == std::string_view::npos) ? output.size() : nl + 1;
            if (line.empty())
                continue;
            if (!sawHeader) {
                sawHeader = true;
                if (line.starts_with("Filesystem"))
                    continue;
            }
            std::string_view       rest  = line;
            const std::string_view fs    = nextSpaceToken(rest);
            const std::string_view kTot  = nextSpaceToken(rest);
            const std::string_view kUsed = nextSpaceToken(rest);
            const std::string_view kFree = nextSpaceToken(rest);
            (void)fs;
            (void)kUsed;
            const auto totalK = parseU64(kTot);
            const auto freeK  = parseU64(kFree);
            if (totalK && freeK && *totalK > 0)
                return std::make_pair(*totalK * 1024ULL, *freeK * 1024ULL);
        }
        return std::nullopt;
    }

    std::vector<SFileEntry> CAdbService::parseLsOutput(const SAdbLocation& dir, std::string_view output) {
        std::vector<SFileEntry>         out;
        std::unordered_set<std::string> seen;
        std::size_t                     pos = 0;
        while (pos < output.size()) {
            const std::size_t nl   = output.find('\n', pos);
            std::string_view  line = (nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos);
            pos                    = (nl == std::string_view::npos) ? output.size() : nl + 1;
            while (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);
            if (line.size() < 12 || line.starts_with("total ") || line.starts_with("ls:"))
                continue;

            const char kind = line.front();
            if (kind != 'd' && kind != '-' && kind != 'l' && kind != 'c' && kind != 'b' && kind != 'p' && kind != 's')
                continue;

            std::string_view       rest  = line;
            const std::string_view mode  = nextSpaceToken(rest);
            const std::string_view links = nextSpaceToken(rest);
            const std::string_view owner = nextSpaceToken(rest);
            const std::string_view group = nextSpaceToken(rest);
            if (mode.size() < 10 || links.empty() || owner.empty() || group.empty())
                continue;

            std::string_view sizeTok = nextSpaceToken(rest);
            if (sizeTok.empty())
                continue;
            // Device nodes have "major, minor" before timestamp.
            if (sizeTok.ends_with(','))
                (void)nextSpaceToken(rest);

            const std::uint64_t    size    = parseU64(sizeTok).value_or(0ULL);
            const std::string_view dateTok = nextSpaceToken(rest);
            const std::string_view timeTok = nextSpaceToken(rest);
            if (dateTok.empty() || timeTok.empty())
                continue;

            std::int64_t modified = 0;
            if (looksLikeIsoDate(dateTok) && looksLikeTime(timeTok)) {
                std::string_view peek = rest;
                const auto       tz   = nextSpaceToken(peek);
                if (looksLikeTzOffset(tz)) {
                    rest     = peek;
                    modified = parseIsoDateTime(dateTok, timeTok, tz);
                } else {
                    modified = parseIsoDateTime(dateTok, timeTok, {});
                }
            } else {
                // Classic BSD/POSIX format: "Mar 14 09:30" or "Mar 14  2025" (3 date tokens).
                (void)nextSpaceToken(rest);
            }

            if (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t'))
                rest.remove_prefix(1);
            if (rest.empty())
                continue;

            const bool  isSymlink = (kind == 'l');
            const bool  isDir     = (kind == 'd');
            std::string name(rest);
            if (isSymlink) {
                if (const std::size_t arrow = name.find(" -> "); arrow != std::string::npos)
                    name.resize(arrow);
            }
            if (!isValidPathComponent(name) || !seen.insert(name).second)
                continue;
            const auto childLoc = dir.child(name);
            if (!childLoc)
                continue;
            const auto classified = CFileClassifier::classify(name, isDir);
            out.push_back(SFileEntry{
                .name        = name,
                .nameLower   = toLowerCopy(name),
                .path        = childLoc->url(),
                .isDir       = isDir,
                .isSymlink   = isSymlink,
                .isHidden    = name.starts_with('.'),
                .size        = isDir ? 0ULL : size,
                .modified    = modified,
                .icon        = classified.icon,
                .systemIcon  = classified.systemIcon,
                .category    = classified.category,
                .thumbable   = false,
                .detail      = "ADB",
                .displayName = name,
            });
        }
        return out;
    }

    std::optional<double> CAdbService::parseTransferProgress(std::string_view chunk) {
        std::optional<double> lastPct;
        std::size_t           pos = 0;
        while ((pos = chunk.find('[', pos)) != std::string_view::npos) {
            const std::size_t pctPos = chunk.find("%]", pos + 1);
            if (pctPos == std::string_view::npos)
                break;
            if (pctPos - pos > 6) {
                ++pos;
                continue;
            }
            const std::string_view num = trimView(chunk.substr(pos + 1, pctPos - pos - 1));
            if (const auto val = parseU64(num); val && *val <= 100) {
                lastPct = static_cast<double>(*val) / 100.0;
                pos     = pctPos + 2;
            } else {
                ++pos;
            }
        }
        return lastPct;
    }

} // namespace loaf
