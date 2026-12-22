#pragma once

#include "../utils/FileUtil.hpp"
#include "../utils/FormatUtil.hpp"
#include "../utils/ProcessUtil.hpp"
#include "../utils/ScopedFd.hpp"
#include "../utils/StringHash.hpp"
#include "../utils/StringUtil.hpp"
#include "Error.hpp"

#include <functional>
#include <stop_token>

namespace loaf {

    template <typename... Ts>
    struct SOverloaded : Ts... {
        using Ts::operator()...;
    };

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
