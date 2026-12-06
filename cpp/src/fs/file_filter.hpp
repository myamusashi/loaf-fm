#pragma once

#include "file_entry.hpp"

#include <string>
#include <string_view>

namespace loaf {

    class CFileFilter {
      public:
        [[nodiscard]] static std::string lowerFilter(std::string_view filter);
        [[nodiscard]] static bool        visible(const SFileEntry& entry, bool showHidden, std::string_view filterLower);
        [[nodiscard]] static bool        fnmatchGlob(std::string_view pattern, std::string_view text);
    };

} // namespace loaf
