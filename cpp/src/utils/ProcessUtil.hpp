#pragma once

#include "qbytearrayview.h"
#include "qstring.h"
#include "qstringlist.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace loaf {

    struct SProcessOutput {
        bool        ok = false;
        std::string stdoutText;
        std::string stderrText;
    };

    struct SCancellableProcessSpec {
        QString                               program        = {};
        QStringList                           args           = {};
        QString                               workingDir     = {};
        std::optional<QByteArrayView>         stdinData      = std::nullopt;
        int                                   timeoutMs      = -1;
        int                                   startTimeoutMs = 5000;
        int                                   pollIntervalMs = 50;
        bool                                  cLocale        = false;
        bool                                  newSession     = false;
        bool                                  discardStdout  = false;
        bool                                  discardStderr  = false;
        std::size_t                           maxStdoutBytes = 0;
        std::size_t                           maxStderrBytes = 0;
        std::function<bool()>                 isCancelled    = {};
        std::function<void(std::string_view)> onStdoutChunk  = {};
        std::function<void(std::string_view)> onStderrChunk  = {};
    };

    struct SCancellableProcessResult {
        bool        ok             = false;
        bool        started        = false;
        bool        cancelled      = false;
        bool        timedOut       = false;
        bool        outputOverflow = false;
        int         exitCode       = -1;
        std::string stdoutText;
        std::string stderrText;
    };

    [[nodiscard]] std::optional<std::filesystem::path> which(std::string_view name);
    [[nodiscard]] std::optional<std::filesystem::path> whichAny(std::span<const std::string_view> names);
    [[nodiscard]] bool                                 isExecutable(const std::filesystem::path& path);

    [[nodiscard]] bool                                 spawnDetached(const QString& program, const QStringList& args, const QString& workingDir = {});
    [[nodiscard]] SProcessOutput            runCapture(const QString& program, const QStringList& args, std::optional<QByteArrayView> stdinData = std::nullopt, int timeoutMs = -1,
                                                       bool cLocale = false);
    [[nodiscard]] SCancellableProcessResult runCaptureCancellable(const SCancellableProcessSpec& spec);

} // namespace loaf
