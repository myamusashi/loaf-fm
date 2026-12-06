#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace loaf {

    [[nodiscard]] std::string           encodeFilePath(const std::filesystem::path& path);
    [[nodiscard]] std::filesystem::path decodeFilePath(std::string_view encoded);
    [[nodiscard]] std::string           unescapeMountPath(std::string_view escaped);
    [[nodiscard]] bool                  isVirtualFilesystem(std::string_view fsType);
    [[nodiscard]] bool                  isRemoteFilesystem(std::string_view fsType);

} // namespace loaf
