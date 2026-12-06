#include "network_keyring.hpp"

#include "../core/async_process.hpp"
#include "../core/util.hpp"
#include "network_service.hpp"

#include "qbytearray.h"
#include "qstring.h"
#include "qstringlist.h"

namespace loaf {

    std::vector<std::string> CNetworkKeyring::keyringAttributes(const SNetworkProfile& profile) {
        const auto [host, hostPort]             = CNetworkService::splitServer(profile.server);
        const std::optional<std::uint16_t> port = profile.port ? profile.port : hostPort;
        std::vector<std::string>           args{
            "xdg:schema", std::string(kGvfsSchema), "server", std::string(host), "protocol", profile.protocol == ENetworkProtocol::Smb ? "smb" : "http",
        };
        const std::string username = trimCopy(profile.username);
        if (!username.empty()) {
            args.emplace_back("user");
            args.push_back(username);
        }
        if (profile.protocol == ENetworkProtocol::Smb) {
            const std::string domain = trimCopy(profile.domain);
            if (!domain.empty()) {
                args.emplace_back("domain");
                args.push_back(domain);
            }
        }
        if (port) {
            args.emplace_back("port");
            args.push_back(std::to_string(*port));
        }
        return args;
    }

    std::optional<std::string> CNetworkKeyring::lookupPassword(const SNetworkProfile& profile) {
        const auto bin = which("secret-tool");
        if (!bin)
            return std::nullopt;
        QStringList args{QStringLiteral("lookup")};
        for (const auto& a : keyringAttributes(profile))
            args.append(QString::fromStdString(a));
        const auto res = runCapture(QString::fromStdString(bin->string()), args, std::nullopt, 4000, true);
        if (!res.ok)
            return std::nullopt;
        std::string pw = res.stdoutText;
        while (!pw.empty() && (pw.back() == '\n' || pw.back() == '\r'))
            pw.pop_back();
        if (pw.empty())
            return std::nullopt;
        return pw;
    }

    bool CNetworkKeyring::storePassword(const SNetworkProfile& profile, std::string_view password) {
        const auto bin = which("secret-tool");
        if (!bin || password.empty())
            return false;
        QStringList args{QStringLiteral("store"), QStringLiteral("--label=Loaf network password (%1)").arg(QString::fromStdString(profile.label()))};
        for (const auto& a : keyringAttributes(profile))
            args.append(QString::fromStdString(a));
        const QByteArray payload(password.data(), static_cast<qsizetype>(password.size()));
        const auto       res = runCapture(QString::fromStdString(bin->string()), args, QByteArrayView(payload), 4000, true);
        return res.ok;
    }

    void CNetworkKeyring::clearPassword(const SNetworkProfile& profile) {
        const auto bin = which("secret-tool");
        if (!bin)
            return;
        QStringList args{QStringLiteral("clear")};
        for (const auto& a : keyringAttributes(profile))
            args.append(QString::fromStdString(a));
        (void)runCapture(QString::fromStdString(bin->string()), args, std::nullopt, 4000, true);
    }

    void CNetworkKeyring::startLookupPassword(const SNetworkProfile& profile, std::move_only_function<void(std::optional<std::string>)> onFinished) {
        const auto secretBin = which("secret-tool");
        if (!secretBin) {
            if (onFinished)
                onFinished(std::nullopt);
            return;
        }
        SAsyncProcessSpec spec;
        spec.program = QString::fromStdString(secretBin->string());
        spec.args << QStringLiteral("lookup");
        for (const auto& a : keyringAttributes(profile))
            spec.args.append(QString::fromStdString(a));
        spec.timeoutMs = 4000;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            if (!res.ok) {
                onFinished(std::nullopt);
                return;
            }
            std::string pw = res.stdoutText;
            while (!pw.empty() && (pw.back() == '\n' || pw.back() == '\r'))
                pw.pop_back();
            if (pw.empty())
                onFinished(std::nullopt);
            else
                onFinished(std::move(pw));
        });
    }

    void CNetworkKeyring::startStorePassword(const SNetworkProfile& profile, std::string_view password, std::move_only_function<void(bool)> onFinished) {
        const auto secretBin = which("secret-tool");
        if (!secretBin || password.empty()) {
            if (onFinished)
                onFinished(false);
            return;
        }
        SAsyncProcessSpec storeSpec;
        storeSpec.program = QString::fromStdString(secretBin->string());
        storeSpec.args << QStringLiteral("store") << QStringLiteral("--label=Loaf network password (%1)").arg(QString::fromStdString(profile.label()));
        for (const auto& a : keyringAttributes(profile))
            storeSpec.args.append(QString::fromStdString(a));
        storeSpec.stdinData = QByteArray(password.data(), static_cast<qsizetype>(password.size()));
        storeSpec.timeoutMs = 4000;
        storeSpec.cLocale   = true;
        CAsyncProcess::start(std::move(storeSpec), [onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (onFinished)
                onFinished(res.ok);
        });
    }

} // namespace loaf
