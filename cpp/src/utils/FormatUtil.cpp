#include "FormatUtil.hpp"

#include <array>
#include <cstddef>
#include <format>

namespace loaf {

    std::string formatSize(std::uint64_t bytes) {
        static constexpr std::array<const char*, 5> kUnits = {"B", "KB", "MB", "GB", "TB"};
        if (bytes < 1024)
            return std::format("{} B", bytes);

        double      value = static_cast<double>(bytes);
        std::size_t idx   = 0;
        while (value >= 1024.0 && idx < 4) {
            value /= 1024.0;
            ++idx;
        }
        return std::format("{:.1f} {}", value, kUnits[idx]);
    }

    std::string formatSpeed(double bytesPerSec) {
        if (bytesPerSec <= 0.0)
            return {};
        if (bytesPerSec < 1024.0)
            return std::format("{:.0f} B/s", bytesPerSec);
        if (bytesPerSec < 1024.0 * 1024.0)
            return std::format("{:.0f} KB/s", bytesPerSec / 1024.0);
        return std::format("{:.1f} MB/s", bytesPerSec / (1024.0 * 1024.0));
    }

    std::string formatEta(std::uint64_t seconds) {
        if (seconds == 0)
            return {};
        if (seconds < 60)
            return std::format("{}s left", seconds);
        const std::uint64_t mins = seconds / 60;
        const std::uint64_t secs = seconds % 60;
        if (mins < 60)
            return std::format("{}m {}s left", mins, secs);
        const std::uint64_t hours = mins / 60;
        const std::uint64_t rem   = mins % 60;
        return std::format("{}h {}m left", hours, rem);
    }

} // namespace loaf
