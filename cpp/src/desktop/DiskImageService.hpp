#pragma once

#include "../core/Error.hpp"
#include "udisks/Client.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    // Classifies mountable disk image files and orchestrates rootless UDisks2 LoopSetup + mount + detach.
    class CDiskImageService {
      public:
        [[nodiscard]] static bool                       isDiskImagePath(std::string_view path);
        [[nodiscard]] static bool                       isDirectMountImagePath(std::string_view path);
        [[nodiscard]] static bool                       isUserLoopImage(const SUdisksBlock& block, const SUdisksBlock* parentLoop);

        [[nodiscard]] static std::optional<std::string> findExistingLoopForImage(const SUdisksSnapshot& snapshot, std::string_view canonicalImagePath);
        [[nodiscard]] static std::vector<SUdisksBlock>  selectMountableBlocksForLoop(const SUdisksSnapshot& snapshot, std::string_view loopObjectPath);

        static void                                     startMountImage(std::string imagePath, std::move_only_function<void(TResult<std::string>)> onFinished);
    };

} // namespace loaf
