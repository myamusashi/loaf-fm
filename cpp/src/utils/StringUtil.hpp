#pragma once

#include <string>
#include <string_view>

namespace loaf {

    [[nodiscard]] std::string_view trimView(std::string_view input) noexcept;
    [[nodiscard]] std::string      trimCopy(std::string_view input);
    [[nodiscard]] std::string      toLowerCopy(std::string_view input);
    [[nodiscard]] bool             equalsIgnoreCase(std::string_view lhs, std::string_view rhs) noexcept;
    [[nodiscard]] bool             asciiLessIgnoreCase(std::string_view lhs, std::string_view rhs) noexcept;
    [[nodiscard]] std::string_view nextSpaceToken(std::string_view& line) noexcept;
    [[nodiscard]] std::string_view nextWsToken(std::string_view& line) noexcept;
    [[nodiscard]] bool             isValidPathComponent(std::string_view name) noexcept;
    void                           scrubString(std::string& secret) noexcept;

    template <typename Fn>
    void forEachLine(std::string_view text, Fn&& fn) {
        std::size_t pos = 0;
        while (pos < text.size()) {
            const std::size_t nl  = text.find('\n', pos);
            const std::size_t end = (nl == std::string_view::npos) ? text.size() : nl;
            if constexpr (std::is_convertible_v<decltype(fn(text.substr(pos, end - pos))), bool>) {
                if (!fn(text.substr(pos, end - pos)))
                    break;
            } else {
                fn(text.substr(pos, end - pos));
            }
            if (nl == std::string_view::npos)
                break;
            pos = nl + 1;
        }
    }

} // namespace loaf
