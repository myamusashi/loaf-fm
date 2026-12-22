#pragma once

#include <cstdint>
#include <string>

namespace loaf {

    [[nodiscard]] std::string formatSize(std::uint64_t bytes);
    [[nodiscard]] std::string formatSpeed(double bytesPerSec);
    [[nodiscard]] std::string formatEta(std::uint64_t seconds);

} // namespace loaf
