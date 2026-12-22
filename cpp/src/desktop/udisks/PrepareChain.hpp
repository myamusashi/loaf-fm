#pragma once

#include "../../core/Error.hpp"

#include <functional>
#include <string>
#include <vector>

namespace loaf::udisks {

    struct SPrepareChainSpec {
        std::vector<std::string>                     unmountDevices    = {};
        std::vector<std::string>                     lockDevices       = {};
        std::function<bool()>                        isCancelled       = {};
        std::function<void()>                        onStartingUnmount = {};
        std::move_only_function<void(TResult<void>)> onFinished        = {};
    };

    // Sequentially unmounts every device in unmountDevices, then locks every device in lockDevices.
    void startUnmountAndLockChain(SPrepareChainSpec spec);

} // namespace loaf::udisks
