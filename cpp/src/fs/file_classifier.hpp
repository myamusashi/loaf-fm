#pragma once

#include "file_entry.hpp"

#include <string>
#include <string_view>

namespace loaf {

    class CFileClassifier {
      public:
        [[nodiscard]] static std::string     extension(std::string_view name);
        [[nodiscard]] static bool            isImageExt(std::string_view ext);
        [[nodiscard]] static bool            isVideoExt(std::string_view ext);
        [[nodiscard]] static bool            isAudioExt(std::string_view ext);
        [[nodiscard]] static SClassifyResult classify(std::string_view name, bool isDir);
    };

} // namespace loaf
