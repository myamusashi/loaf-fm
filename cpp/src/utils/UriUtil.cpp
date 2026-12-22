#include "UriUtil.hpp"

#include <cctype>
#include <cstddef>
#include <format>

namespace loaf {

    std::string hexEncode(std::string_view input) {
        static constexpr char kHex[] = "0123456789abcdef";
        std::string           out;
        out.reserve(input.size() * 2);
        for (const char raw : input) {
            const auto b = static_cast<unsigned char>(raw);
            out.push_back(kHex[(b >> 4U) & 0x0FU]);
            out.push_back(kHex[b & 0x0FU]);
        }
        return out;
    }

    std::optional<std::string> hexDecode(std::string_view input) {
        if ((input.size() % 2U) != 0U)
            return std::nullopt;
        std::string out;
        out.reserve(input.size() / 2U);
        for (std::size_t i = 0; i < input.size(); i += 2) {
            const int hi = hexNibble(input[i]);
            const int lo = hexNibble(input[i + 1]);
            if (hi < 0 || lo < 0)
                return std::nullopt;
            out.push_back(static_cast<char>((hi << 4) | lo));
        }
        return out;
    }

    std::string percentEncode(std::string_view input) {
        static constexpr char kHex[] = "0123456789ABCDEF";
        std::string           out;
        out.reserve(input.size());
        for (const char raw : input) {
            const auto c = static_cast<unsigned char>(raw);
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
                out.push_back(static_cast<char>(c));
            } else {
                out.push_back('%');
                out.push_back(kHex[(c >> 4U) & 0x0FU]);
                out.push_back(kHex[c & 0x0FU]);
            }
        }
        return out;
    }

    std::optional<std::string> percentDecode(std::string_view input) {
        std::string out;
        out.reserve(input.size());
        for (std::size_t i = 0; i < input.size(); ++i) {
            if (input[i] == '%') {
                if (i + 2 >= input.size())
                    return std::nullopt;
                const int hi = hexNibble(input[i + 1]);
                const int lo = hexNibble(input[i + 2]);
                if (hi < 0 || lo < 0)
                    return std::nullopt;
                const int decoded = (hi << 4) | lo;
                if (decoded == 0)
                    return std::nullopt;
                out.push_back(static_cast<char>(decoded));
                i += 2;
            } else {
                out.push_back(input[i]);
            }
        }
        return out;
    }

    std::string percentDecodeLoose(std::string_view input) {
        std::string out;
        out.reserve(input.size());
        std::size_t i = 0;
        while (i < input.size()) {
            if (input[i] == '%' && i + 2 < input.size()) {
                const int hi = hexNibble(input[i + 1]);
                const int lo = hexNibble(input[i + 2]);
                if (hi >= 0 && lo >= 0) {
                    out.push_back(static_cast<char>((hi << 4) | lo));
                    i += 3;
                    continue;
                }
            }
            out.push_back(input[i]);
            ++i;
        }
        return out;
    }

    std::string encodeFilePath(const std::filesystem::path& path) {
        const std::string          raw = path.string();
        std::string                out;
        constexpr std::string_view kSafe = "-_.~/!*'()";
        for (const unsigned char b : raw) {
            if (std::isalnum(b) != 0 || kSafe.find(static_cast<char>(b)) != std::string_view::npos)
                out.push_back(static_cast<char>(b));
            else
                out += std::format("%{:02X}", static_cast<unsigned int>(b));
        }
        return out;
    }

    std::filesystem::path decodeFilePath(std::string_view encoded) {
        std::string out;
        out.reserve(encoded.size());
        std::size_t i = 0;
        while (i < encoded.size()) {
            if (encoded[i] == '%' && i + 2 < encoded.size()) {
                const int hi = hexNibble(encoded[i + 1]);
                const int lo = hexNibble(encoded[i + 2]);
                if (hi >= 0 && lo >= 0) {
                    const int decoded = (hi << 4) | lo;
                    if (decoded == 0)
                        return {};
                    out.push_back(static_cast<char>(decoded));
                    i += 3;
                    continue;
                }
            }
            out.push_back(encoded[i]);
            ++i;
        }
        return std::filesystem::path(out);
    }

    std::string pathToFileUri(const std::filesystem::path& path) {
        const std::string bytes = path.native();
        std::string       uri;
        uri.reserve(bytes.size() + 7);
        uri += "file://";
        for (const char raw : bytes) {
            const auto b = static_cast<unsigned char>(raw);
            if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') || b == '-' || b == '.' || b == '_' || b == '~' || b == '/')
                uri.push_back(static_cast<char>(b));
            else
                uri += std::format("%{:02X}", b);
        }
        return uri;
    }

    std::optional<std::filesystem::path> fileUriToPath(std::string_view uri) {
        if (!uri.starts_with("file://"))
            return std::nullopt;
        std::string_view rest = uri.substr(7);
        if (rest.starts_with("localhost/"))
            rest.remove_prefix(9);
        if (!rest.starts_with('/'))
            return std::nullopt;

        std::string out;
        out.reserve(rest.size());
        std::size_t i = 0;
        while (i < rest.size()) {
            if (rest[i] == '%' && i + 2 < rest.size()) {
                const int hi = hexNibble(rest[i + 1]);
                const int lo = hexNibble(rest[i + 2]);
                if (hi >= 0 && lo >= 0) {
                    const int decoded = (hi << 4) | lo;
                    if (decoded == 0)
                        return std::nullopt;
                    out.push_back(static_cast<char>(decoded));
                    i += 3;
                    continue;
                }
            }
            if (rest[i] == '\0')
                return std::nullopt;
            out.push_back(rest[i]);
            ++i;
        }
        std::filesystem::path p(out);
        if (p.is_absolute())
            return p;
        return std::nullopt;
    }

} // namespace loaf
