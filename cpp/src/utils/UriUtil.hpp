#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace loaf {

    [[nodiscard]] constexpr int hexNibble(char c) noexcept {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F')
            return 10 + (c - 'A');
        return -1;
    }

    [[nodiscard]] std::string                          hexEncode(std::string_view input);
    [[nodiscard]] std::optional<std::string>           hexDecode(std::string_view input);
    [[nodiscard]] std::string                          percentEncode(std::string_view input);
    [[nodiscard]] std::optional<std::string>           percentDecode(std::string_view input);
    [[nodiscard]] std::string                          percentDecodeLoose(std::string_view input);
    [[nodiscard]] std::string                          encodeFilePath(const std::filesystem::path& path);
    [[nodiscard]] std::filesystem::path                decodeFilePath(std::string_view encoded);
    [[nodiscard]] std::string                          pathToFileUri(const std::filesystem::path& path);
    [[nodiscard]] std::optional<std::filesystem::path> fileUriToPath(std::string_view uri);

} // namespace loaf
