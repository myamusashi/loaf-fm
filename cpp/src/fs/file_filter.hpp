#pragma once

#include "file_entry.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace loaf {

    struct SCompiledFilter {
        enum class EMode : std::uint8_t {
            Empty,
            Size,
            Glob,
            Substring,
        };

        EMode              mode           = EMode::Empty;
        bool               allowDotHidden = false;
        std::uint8_t       sizeOp         = 0;
        std::uint64_t      sizeThreshold  = 0;
        std::string_view   pattern;

        [[nodiscard]] bool matches(const SFileEntry& entry, bool showHidden) const noexcept;
    };

    class CFileFilter {
      public:
        [[nodiscard]] static std::string     lowerFilter(std::string_view filter);
        [[nodiscard]] static SCompiledFilter compile(std::string_view filterLower) noexcept;
        [[nodiscard]] static bool            visible(const SFileEntry& entry, bool showHidden, std::string_view filterLower);
        [[nodiscard]] static bool            fnmatchGlob(std::string_view pattern, std::string_view text);
    };

} // namespace loaf
