#pragma once

#include "error.hpp"
#include "scoped_fd.hpp"
#include "string_hash.hpp"

#include "qbytearray.h"
#include "qbytearrayview.h"
#include "qstring.h"
#include "qstringlist.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    template <typename... Ts>
    struct SOverloaded : Ts... {
        using Ts::operator()...;
    };

    struct SProcessOutput {
        bool        ok = false;
        std::string stdoutText;
        std::string stderrText;
    };

    [[nodiscard]] std::optional<std::filesystem::path> which(std::string_view name);
    [[nodiscard]] std::optional<std::filesystem::path> whichAny(std::span<const std::string_view> names);
    [[nodiscard]] bool                                 isExecutable(const std::filesystem::path& path);

    [[nodiscard]] bool                                 spawnDetached(const QString& program, const QStringList& args, const QString& workingDir = {});
    [[nodiscard]] SProcessOutput        runCapture(const QString& program, const QStringList& args, std::optional<QByteArrayView> stdinData = std::nullopt, int timeoutMs = -1,
                                                   bool cLocale = false);

    [[nodiscard]] std::string           trimCopy(std::string_view input);
    [[nodiscard]] std::string           toLowerCopy(std::string_view input);

    [[nodiscard]] std::filesystem::path homeDir();
    [[nodiscard]] std::filesystem::path configHome();
    [[nodiscard]] std::filesystem::path dataHome();
    [[nodiscard]] std::filesystem::path cacheHome();
    [[nodiscard]] std::vector<std::filesystem::path> dataDirs();

    [[nodiscard]] TResult<void>                      writeAtomic(const std::filesystem::path& path, std::span<const std::byte> data);
    [[nodiscard]] TResult<void>                      writeAtomic(const std::filesystem::path& path, std::string_view data);

    [[nodiscard]] std::string                        formatSize(std::uint64_t bytes);

    // Dispatches background tasks onto the single shared CWorkerThread (interactive ahead of bulk).
    void                          runInteractive(std::move_only_function<void()> task);
    void                          runInteractive(std::move_only_function<void(std::stop_token)> task);
    void                          runBulk(std::move_only_function<void()> task);
    void                          runBulk(std::move_only_function<void(std::stop_token)> task);
    [[nodiscard]] bool            hasInteractivePending() noexcept;
    void                          yieldToInteractive();
    [[nodiscard]] std::stop_token workerStopToken() noexcept;
    [[nodiscard]] bool            workerStopRequested() noexcept;

    // Return freed heap arenas back to the OS on glibc (no-op elsewhere).
    void releaseUnusedHeap();

} // namespace loaf
