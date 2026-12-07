#pragma once

#include <cstddef>
#include <functional>
#include <string_view>

namespace loaf {

    // Transparent string hasher enabling zero-allocation std::string_view lookups in unordered containers.
    struct SStringHash {
        using is_transparent = void;

        [[nodiscard]] std::size_t operator()(std::string_view sv) const noexcept {
            return std::hash<std::string_view>{}(sv);
        }
    };

} // namespace loaf
