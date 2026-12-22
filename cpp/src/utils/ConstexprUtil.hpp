#pragma once

#include <algorithm>
#include <array>
#include <string_view>

namespace loaf {

    template <typename T, std::size_t N>
    [[nodiscard]] consteval std::array<T, N> makeSortedArray(std::array<T, N> arr) {
        std::ranges::sort(arr);
        return arr;
    }

    template <typename... Ts>
    [[nodiscard]] consteval std::array<std::string_view, sizeof...(Ts)> makeSortedStringViews(Ts... items) {
        std::array<std::string_view, sizeof...(Ts)> arr{std::string_view(items)...};
        std::ranges::sort(arr);
        return arr;
    }

} // namespace loaf
