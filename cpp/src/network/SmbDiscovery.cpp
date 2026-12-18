#include "SmbDiscovery.hpp"

#include "../core/AsyncProcess.hpp"
#include "../core/Util.hpp"
#include "AvahiSmbBrowser.hpp"
#include "NetworkService.hpp"

#include "qhostaddress.h"
#include "qurl.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <memory>
#include <sstream>

namespace loaf {
    namespace {

        std::string_view trimView(std::string_view input) {
            while (!input.empty() && std::isspace(static_cast<unsigned char>(input.front())) != 0)
                input.remove_prefix(1);
            while (!input.empty() && std::isspace(static_cast<unsigned char>(input.back())) != 0)
                input.remove_suffix(1);
            return input;
        }

        bool eqIgnoreCase(std::string_view a, std::string_view b) {
            if (a.size() != b.size())
                return false;
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
                    return false;
            }
            return true;
        }

        void addFoundServer(std::map<std::string, SDiscoveredServer>& found, std::string server, std::string name, std::string address, std::string_view source) {
            std::string key = CNetworkService::normalizedServer(server);
            if (key.empty())
                return;

            std::string targetKey = key;
            for (const auto& [k, d] : found) {
                const bool sameServer  = k == key;
                const bool sameAddress = !address.empty() && !d.address.empty() && eqIgnoreCase(d.address, address);
                if (sameServer || sameAddress) {
                    targetKey = k;
                    break;
                }
            }

            auto [it, inserted] = found.try_emplace(targetKey,
                                                    SDiscoveredServer{
                                                        .server  = server,
                                                        .name    = name,
                                                        .address = address,
                                                        .shares  = {},
                                                        .source  = std::string(source),
                                                    });
            if (inserted)
                return;

            auto& entry = it->second;
            if (trimCopy(entry.name).empty() || (entry.name == entry.server && !name.empty()))
                entry.name = std::move(name);
            if (entry.address.empty() && !address.empty())
                entry.address = std::move(address);
            if (server.find('.') != std::string::npos && entry.server.find('.') == std::string::npos && entry.server.find(':') == std::string::npos &&
                server.find(':') == std::string::npos) {
                entry.server = std::move(server);
            }
            if (source == "mdns" || entry.source.empty())
                entry.source = std::string(source);
        }

        QStringList gioNetworkListArguments() {
            return {QStringLiteral("list"), QStringLiteral("--attributes=standard::target-uri"), QStringLiteral("network:///")};
        }

        QStringList smbShareProbeArguments(const SDiscoveredServer& server) {
            const auto [host, port]       = CNetworkService::splitServer(server.server);
            const std::string_view target = server.address.empty() ? host : std::string_view(server.address);
            QStringList            args{QStringLiteral("-g"), QStringLiteral("-N")};
            if (port)
                args << QStringLiteral("-p") << QString::number(*port);
            args << QStringLiteral("-L") << QString::fromUtf8(target.data(), static_cast<qsizetype>(target.size()));
            return args;
        }

        struct SDiscoverState {
            std::map<std::string, SDiscoveredServer>                      found;
            int                                                           pendingProbes = 0;
            std::vector<SDiscoveredServer>                                results;
            std::size_t                                                   shareIdx = 0;
            QString                                                       smbclientProgram;
            std::move_only_function<void(std::vector<SDiscoveredServer>)> onFinished;
        };

        void probeNextSmbShare(std::shared_ptr<SDiscoverState> state) {
            if (!state)
                return;
            if (state->smbclientProgram.isEmpty() || state->shareIdx >= state->results.size() || state->shareIdx >= 12) {
                if (state->onFinished)
                    state->onFinished(std::move(state->results));
                return;
            }
            const std::size_t idx = state->shareIdx++;
            SAsyncProcessSpec spec;
            spec.program   = state->smbclientProgram;
            spec.args      = smbShareProbeArguments(state->results[idx]);
            spec.timeoutMs = 2500;
            spec.cLocale   = true;
            CAsyncProcess::start(std::move(spec), [state = std::move(state), idx](SAsyncProcessResult res) mutable {
                if (!res.stdoutText.empty())
                    state->results[idx].shares = CSmbDiscovery::parseSmbclientShares(res.stdoutText);
                probeNextSmbShare(std::move(state));
            });
        }

        void finishDiscoveryStage(std::shared_ptr<SDiscoverState> state) {
            if (!state || --state->pendingProbes > 0)
                return;
            state->results.reserve(state->found.size());
            for (auto& [key, srv] : state->found)
                state->results.push_back(std::move(srv));
            if (const auto smb = which("smbclient"))
                state->smbclientProgram = QString::fromStdString(smb->string());
            probeNextSmbShare(std::move(state));
        }

    } // namespace

    void CSmbDiscovery::addAvahiRecord(std::string_view name, std::string_view service, std::string_view host, std::string_view address,
                                       std::map<std::string, SDiscoveredServer>& found) {
        const std::string_view trimmedService = trimView(service);
        if (trimmedService != "_smb._tcp" && trimmedService != "_nmb._tcp" && trimmedService != "_workstation._tcp")
            return;
        const std::string trimmedName    = trimCopy(name);
        const std::string trimmedHost    = trimCopy(host);
        const std::string trimmedAddress = trimCopy(address);
        std::string       server         = trimmedHost.empty() ? trimmedAddress : trimmedHost;
        while (!server.empty() && server.back() == '.')
            server.pop_back();
        if (server.empty())
            return;
        addFoundServer(found, std::move(server), trimmedName, trimmedAddress, "mdns");
    }

    void CSmbDiscovery::parseNmblookup(std::string_view output, std::map<std::string, SDiscoveredServer>& found) {
        std::istringstream ss{std::string(output)};
        std::string        line;
        std::string        address;
        while (std::getline(ss, line)) {
            const std::string_view     row    = trimView(line);
            constexpr std::string_view header = "Looking up status of ";
            if (row.starts_with(header)) {
                const std::string_view value = row.substr(header.size());
                QHostAddress           parsedAddress;
                if (parsedAddress.setAddress(QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()))) && parsedAddress.protocol() == QAbstractSocket::IPv4Protocol)
                    address = parsedAddress.toString().toStdString();
                else
                    address.clear();
                continue;
            }
            if (row.empty() || row.starts_with("No reply from ") || !std::isspace(static_cast<unsigned char>(line.front())))
                address.clear();
            if (address.empty())
                continue;

            constexpr std::string_view suffix    = " <20> - ";
            const auto                 separator = row.find(suffix);
            if (separator == std::string_view::npos)
                continue;
            const auto name  = trimView(row.substr(0, separator));
            const auto flags = row.substr(separator + suffix.size());
            if (name.empty() || name == "*" || eqIgnoreCase(name, "__MSBROWSE__") || flags.contains("<GROUP>") || !flags.contains("<ACTIVE>"))
                continue;
            addFoundServer(found, std::string(name), std::string(name), std::move(address), "netbios");
            address.clear();
        }
    }

    void CSmbDiscovery::parseGioNetwork(std::string_view output, std::map<std::string, SDiscoveredServer>& found) {
        std::istringstream ss{std::string(output)};
        std::string        line;
        while (std::getline(ss, line)) {
            constexpr std::string_view attribute = "\tstandard::target-uri=";
            const auto                 offset    = line.find(attribute);
            if (offset == std::string::npos)
                continue;
            const std::string_view target = trimView(std::string_view(line).substr(offset + attribute.size()));
            const QUrl             uri(QString::fromUtf8(target.data(), static_cast<qsizetype>(target.size())), QUrl::StrictMode);
            if (!uri.isValid() || uri.scheme() != QLatin1StringView("smb") || uri.host().isEmpty())
                continue;
            const std::string server = uri.authority(QUrl::FullyEncoded).toStdString();
            if (server.contains('@'))
                continue;
            addFoundServer(found, server, server, {}, "gvfs");
        }
    }

    std::vector<std::string> CSmbDiscovery::parseSmbclientShares(std::string_view output) {
        std::vector<std::string> shares;
        std::istringstream       ss{std::string(output)};
        std::string              line;
        while (std::getline(ss, line)) {
            const std::string trimmed = trimCopy(line);
            const std::size_t p1      = trimmed.find('|');
            if (p1 == std::string::npos)
                continue;
            const std::string_view kind = std::string_view(trimmed).substr(0, p1);
            if (!eqIgnoreCase(kind, "Disk"))
                continue;
            const std::size_t p2   = trimmed.find('|', p1 + 1);
            const std::string name = trimCopy(p2 == std::string::npos ? std::string_view(trimmed).substr(p1 + 1) : std::string_view(trimmed).substr(p1 + 1, p2 - p1 - 1));
            if (name.empty() || name.back() == '$')
                continue;
            if (std::ranges::none_of(shares, [&](const std::string& s) { return eqIgnoreCase(s, name); }))
                shares.push_back(name);
        }
        std::ranges::sort(shares, [](const std::string& a, const std::string& b) { return toLowerCopy(a) < toLowerCopy(b); });
        return shares;
    }

    std::optional<std::string_view> CSmbDiscovery::xmlTagText(std::string_view xml, std::string_view tag) {
        const std::string open  = std::format("<{}", tag);
        const std::string close = std::format("</{}>", tag);
        std::size_t       from  = 0;
        while (from < xml.size()) {
            const std::size_t start = xml.find(open, from);
            if (start == std::string_view::npos)
                return std::nullopt;
            const std::size_t afterPos = start + open.size();
            if (afterPos >= xml.size())
                return std::nullopt;
            const char nextCh = xml[afterPos];
            if (nextCh != '>' && nextCh != ' ' && nextCh != '\t' && nextCh != '\n' && nextCh != '\r') {
                from = afterPos;
                continue;
            }
            const std::size_t gt = xml.find('>', afterPos);
            if (gt == std::string_view::npos)
                return std::nullopt;
            const std::size_t contentStart = gt + 1;
            const std::size_t end          = xml.find(close, contentStart);
            if (end == std::string_view::npos)
                return std::nullopt;
            return xml.substr(contentStart, end - contentStart);
        }
        return std::nullopt;
    }

    std::optional<std::string> CSmbDiscovery::hostFromUrl(std::string_view url) {
        if (const std::size_t sep = url.find("://"); sep != std::string_view::npos)
            url = url.substr(sep + 3);
        const std::size_t      cut       = url.find_first_of("/?#");
        const std::string_view authority = trimView(cut == std::string_view::npos ? url : url.substr(0, cut));
        if (authority.empty())
            return std::nullopt;
        if (authority.starts_with('[')) {
            const std::size_t close = authority.find(']');
            if (close == std::string_view::npos)
                return std::nullopt;
            return std::string(authority.substr(1, close - 1));
        }
        const std::size_t colon = authority.find(':');
        const std::string host  = trimCopy(colon == std::string_view::npos ? authority : authority.substr(0, colon));
        if (host.empty())
            return std::nullopt;
        return host;
    }

    void CSmbDiscovery::parseWsDiscoveryResponse(std::string_view xml, std::map<std::string, SDiscoveredServer>& found) {
        std::optional<std::string> computer;
        if (const auto c = xmlTagText(xml, "wsdp:Computer")) {
            const std::string t = trimCopy(*c);
            if (!t.empty())
                computer = t;
        }
        const auto addrs = xmlTagText(xml, "d:XAddrs");
        if (!addrs)
            return;
        std::istringstream ss{std::string(*addrs)};
        std::string        url;
        while (ss >> url) {
            const auto address = hostFromUrl(url);
            if (!address)
                continue;
            const std::string name = computer.value_or(*address);
            addFoundServer(found, name, name, *address, "ws-discovery");
        }
    }

    std::vector<SDiscoveredServer> CSmbDiscovery::discoverSmbServers() {
        std::map<std::string, SDiscoveredServer> found;

        for (const SAvahiServiceRecord& rec : CAvahiSmbBrowser::discoverSync(3500))
            addAvahiRecord(rec.name, rec.service, rec.host, rec.address, found);

        if (const auto nmb = which("nmblookup")) {
            const auto res = runCapture(QString::fromStdString(nmb->string()), {QStringLiteral("-S"), QStringLiteral("*")}, std::nullopt, 2500, true);
            if (res.ok || !res.stdoutText.empty())
                parseNmblookup(res.stdoutText, found);
        }

        if (const auto gio = which("gio")) {
            const auto res = runCapture(QString::fromStdString(gio->string()), gioNetworkListArguments(), std::nullopt, 3500, true);
            if (res.ok || !res.stdoutText.empty())
                parseGioNetwork(res.stdoutText, found);
        }

        const auto                     smbclient = which("smbclient");
        std::vector<SDiscoveredServer> out;
        out.reserve(found.size());
        std::size_t probed = 0;
        for (auto& [key, srv] : found) {
            if (smbclient && probed < 12) {
                ++probed;
                const auto res = runCapture(QString::fromStdString(smbclient->string()), smbShareProbeArguments(srv), std::nullopt, 2500, true);
                if (!res.stdoutText.empty())
                    srv.shares = parseSmbclientShares(res.stdoutText);
            }
            out.push_back(std::move(srv));
        }
        return out;
    }

    void CSmbDiscovery::startDiscoverSmbServers(std::move_only_function<void(std::vector<SDiscoveredServer>)> onFinished) {
        auto state        = std::make_shared<SDiscoverState>();
        state->onFinished = std::move(onFinished);

        const auto nmb = which("nmblookup");
        const auto gio = which("gio");

        state->pendingProbes = 1 + (nmb ? 1 : 0) + (gio ? 1 : 0);

        CAvahiSmbBrowser::start(3500, [state](std::vector<SAvahiServiceRecord> records) {
            for (const SAvahiServiceRecord& rec : records)
                addAvahiRecord(rec.name, rec.service, rec.host, rec.address, state->found);
            finishDiscoveryStage(state);
        });
        if (nmb) {
            SAsyncProcessSpec spec;
            spec.program   = QString::fromStdString(nmb->string());
            spec.args      = {QStringLiteral("-S"), QStringLiteral("*")};
            spec.timeoutMs = 2500;
            spec.cLocale   = true;
            CAsyncProcess::start(std::move(spec), [state](SAsyncProcessResult res) {
                if (res.ok || !res.stdoutText.empty())
                    parseNmblookup(res.stdoutText, state->found);
                finishDiscoveryStage(state);
            });
        }
        if (gio) {
            SAsyncProcessSpec spec;
            spec.program   = QString::fromStdString(gio->string());
            spec.args      = gioNetworkListArguments();
            spec.timeoutMs = 3500;
            spec.cLocale   = true;
            CAsyncProcess::start(std::move(spec), [state](SAsyncProcessResult res) {
                if (res.ok || !res.stdoutText.empty())
                    parseGioNetwork(res.stdoutText, state->found);
                finishDiscoveryStage(state);
            });
        }
    }

} // namespace loaf
