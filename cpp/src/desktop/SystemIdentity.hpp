#pragma once

#include <string>

namespace loaf {

    [[nodiscard]] std::string readSystemHostname();
    [[nodiscard]] std::string detectDeviceType();

} // namespace loaf
