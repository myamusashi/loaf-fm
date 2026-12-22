#include "Service.hpp"

#include "../core/AsyncProcess.hpp"
#include "../core/Message.hpp"
#include "../core/Util.hpp"
#include "keyring/Service.hpp"
#include "RcloneService.hpp"
#include "mount/GioRunner.hpp"

namespace loaf {

    SMountResult CNetworkService::mountProfile(const SNetworkProfile& profile, std::optional<std::string_view> password, bool remember, EMountAuthMode mode, bool trustHostKey) {
        if (profile.protocol == ENetworkProtocol::Rclone)
            return CRcloneService::mount(profile);

        if (const auto existing = findMountPoint(profile))
            return {true, false, existing->string(), {}};

        const auto gio = which("gio");
        if (!gio)
            return {false, false, {}, SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString()};

        std::string resolvedPw;
        const bool  hasExplicitPw = mode != EMountAuthMode::Guest && password.has_value() && (mode == EMountAuthMode::ExplicitPassword || !password->empty());
        if (hasExplicitPw) {
            resolvedPw = std::string(*password);
        } else if (mode == EMountAuthMode::Auto) {
            if (const auto cached = CNetworkKeyring::lookupPassword(profile))
                resolvedPw = *cached;
        }

        const QString            gioProgram = QString::fromStdString(gio->string());
        const auto               attempts   = mount::buildMountAttempts(profile, resolvedPw, hasExplicitPw, mode, gioProgram, trustHostKey);
        mount::SGioAttemptResult lastRes;

        for (std::size_t i = 0; i < attempts.size(); ++i) {
            lastRes = mount::runGioMountSync(attempts[i]);
            if (lastRes.hostKeyPrompted)
                return {false, false, {}, SMessage::key(EMessageKey::NetworkErrorSftpHostKeyRejected).toJsonString(), false, true, std::move(lastRes.hostKeyMessage)};
            if (lastRes.ok) {
                const bool passwordSaveFailed = remember && hasExplicitPw && !resolvedPw.empty() && !CNetworkKeyring::storePassword(profile, resolvedPw);
                const auto mp                 = findMountPoint(profile);
                return {true, false, mp ? mp->string() : std::string{}, {}, passwordSaveFailed};
            }
            if (const auto mp = findMountPoint(profile))
                return {true, false, mp->string(), {}};
            if (!lastRes.authFail)
                break;
        }

        if (lastRes.authFail)
            return {false, true, {}, trimCopy(lastRes.stderrText)};

        return {false, false, {}, mount::mountFailureMessage(profile.protocol, lastRes.stderrText)};
    }

    TResult<void> CNetworkService::unmountProfile(const SNetworkProfile& profile) {
        if (profile.protocol == ENetworkProtocol::Rclone)
            return CRcloneService::unmount(profile);

        const auto gio = which("gio");
        if (!gio)
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString()));
        const QString target = QString::fromStdString(unmountTarget(profile));
        const auto    res    = runCapture(QString::fromStdString(gio->string()), {QStringLiteral("mount"), QStringLiteral("-u"), target}, std::nullopt, 8000, true);
        if (!res.ok) {
            const std::string err = trimCopy(res.stderrText);
            return std::unexpected(SError::io(err.empty() ? "Could not unmount network share" : err));
        }
        return {};
    }

    void CNetworkService::startMountProfile(SNetworkProfile profile, std::optional<std::string> password, bool remember, std::move_only_function<void(SMountResult)> onFinished,
                                            EMountAuthMode mode, bool trustHostKey) {
        if (profile.protocol == ENetworkProtocol::Rclone) {
            CRcloneService::startMount(std::move(profile), std::move(onFinished));
            return;
        }
        if (const auto existing = findMountPoint(profile)) {
            if (onFinished)
                onFinished(SMountResult{true, false, existing->string(), {}});
            return;
        }
        const auto gio = which("gio");
        if (!gio) {
            if (onFinished)
                onFinished(SMountResult{false, false, {}, SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString()});
            return;
        }
        const QString gioProgram    = QString::fromStdString(gio->string());
        const bool    hasExplicitPw = mode != EMountAuthMode::Guest && password.has_value() && (mode == EMountAuthMode::ExplicitPassword || !password->empty());
        if (hasExplicitPw || mode != EMountAuthMode::Auto) {
            const std::string pw       = password.value_or(std::string{});
            auto              attempts = mount::buildMountAttempts(profile, pw, hasExplicitPw, mode, gioProgram, trustHostKey);
            mount::runMountAttemptsAsync(std::move(profile), std::move(attempts), 0, pw, hasExplicitPw, remember, std::move(onFinished));
            return;
        }
        CNetworkKeyring::startLookupPassword(profile,
                                             [profile, remember, gioProgram, mode, trustHostKey, onFinished = std::move(onFinished)](std::optional<std::string> cachedPw) mutable {
                                                 const std::string pw       = cachedPw.value_or(std::string{});
                                                 auto              attempts = mount::buildMountAttempts(profile, pw, false, mode, gioProgram, trustHostKey);
                                                 mount::runMountAttemptsAsync(std::move(profile), std::move(attempts), 0, pw, false, remember, std::move(onFinished));
                                             });
    }

    void CNetworkService::startUnmountProfile(SNetworkProfile profile, std::move_only_function<void(TResult<void>)> onFinished) {
        if (profile.protocol == ENetworkProtocol::Rclone) {
            CRcloneService::startUnmount(std::move(profile), std::move(onFinished));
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
        spec.args      = {QStringLiteral("mount"), QStringLiteral("-u"), QString::fromStdString(unmountTarget(profile))};
        spec.timeoutMs = 8000;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            if (!res.ok) {
                std::string err = trimCopy(res.stderrText);
                if (err.empty())
                    err = "Could not unmount network share";
                onFinished(std::unexpected(SError::io(std::move(err))));
                return;
            }
            onFinished({});
        });
    }

} // namespace loaf
