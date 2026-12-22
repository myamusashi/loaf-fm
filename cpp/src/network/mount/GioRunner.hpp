#pragma once

#include "../Service.hpp"

#include "qstring.h"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf::mount {

    struct SGioMountAttempt {
        QString     gioProgram;
        QString     uri;
        bool        anonymous = false;
        std::string username;
        std::string domain;
        std::string password;
        int         timeoutMs    = 15000;
        bool        trustHostKey = false;
    };

    struct SGioAttemptResult {
        bool        ok              = false;
        bool        authFail        = false;
        std::string stdoutText      = {};
        std::string stderrText      = {};
        bool        hostKeyPrompted = false;
        std::string hostKeyMessage  = {};
    };

    [[nodiscard]] std::vector<SGioMountAttempt> buildMountAttempts(const SNetworkProfile& profile, const std::string& resolvedPw, bool hasExplicitPw, EMountAuthMode mode,
                                                                   const QString& gioProgram, bool trustHostKey);
    [[nodiscard]] std::string                   mountFailureMessage(ENetworkProtocol protocol, std::string_view stderrText);
    [[nodiscard]] SGioAttemptResult             runGioMountSync(const SGioMountAttempt& attempt);
    void runMountAttemptsAsync(SNetworkProfile profile, std::vector<SGioMountAttempt> attempts, std::size_t idx, std::string resolvedPw, bool hasExplicitPw, bool remember,
                               std::move_only_function<void(SMountResult)> onFinished);

} // namespace loaf::mount
