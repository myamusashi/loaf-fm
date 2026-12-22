#include "SystemIdentity.hpp"

#include "../utils/FileUtil.hpp"
#include "../utils/StringUtil.hpp"

#include <filesystem>
#include <system_error>

namespace loaf {

    std::string readSystemHostname() {
        if (const auto s = readTextFile("/proc/sys/kernel/hostname"); s.has_value()) {
            const std::string_view trimmed = trimView(*s);
            if (!trimmed.empty())
                return std::string(trimmed);
        }
        return "PC";
    }

    std::string detectDeviceType() {
        if (const auto chassis = readTextFile("/sys/class/dmi/id/chassis_type"); chassis.has_value()) {
            const std::string_view t = trimView(*chassis);
            if (t == "8" || t == "9" || t == "10" || t == "11" || t == "14" || t == "30" || t == "31" || t == "32")
                return "laptop";
        }
        std::error_code ec;
        if (std::filesystem::exists("/sys/class/power_supply/BAT0", ec) || std::filesystem::exists("/sys/class/power_supply/BAT1", ec))
            return "laptop";
        return "desktop";
    }

} // namespace loaf
