#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace loaf {

    [[nodiscard]] std::string  posixUserName(std::uint32_t uid);
    [[nodiscard]] std::string  posixGroupName(std::uint32_t gid);
    [[nodiscard]] std::string  formatLocalTimestamp(std::int64_t secs);
    [[nodiscard]] std::string  formatPermissionBits(std::uint32_t mode);
    [[nodiscard]] std::int64_t birthTimeSeconds(const std::filesystem::path& path);

} // namespace loaf
