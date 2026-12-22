#pragma once

#include <string>
#include <string_view>

namespace loaf {

    [[nodiscard]] std::string readProcMounts();
    [[nodiscard]] std::string unescapeMountPath(std::string_view escaped);
    [[nodiscard]] bool        isVirtualFilesystem(std::string_view fsType);
    [[nodiscard]] bool        isRemoteFilesystem(std::string_view fsType);

} // namespace loaf
