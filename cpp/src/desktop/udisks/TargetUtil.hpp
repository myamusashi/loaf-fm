#pragma once

#include "Client.hpp"

#include <string>
#include <string_view>

namespace loaf::udisks {

    [[nodiscard]] bool        isRemovableBus(std::string_view bus);
    [[nodiscard]] bool        isProtectedMountPoint(std::string_view mountPoint);
    [[nodiscard]] bool        isExcludedWholeDevice(const SUdisksBlock& block);
    [[nodiscard]] std::string buildDriveDisplayName(const SUdisksDrive& drive, std::string_view device);

} // namespace loaf::udisks
