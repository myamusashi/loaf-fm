#include "StringUtil.hpp"

#include <cctype>
#include <cstddef>

namespace loaf {

    std::string_view trimView(std::string_view input) noexcept {
        while (!input.empty() && std::isspace(static_cast<unsigned char>(input.front())) != 0)
            input.remove_prefix(1);
        while (!input.empty() && std::isspace(static_cast<unsigned char>(input.back())) != 0)
            input.remove_suffix(1);
        return input;
    }

    std::string trimCopy(std::string_view input) {
        return std::string(trimView(input));
    }

    std::string toLowerCopy(std::string_view input) {
        std::string out(input);
        for (char& c : out)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    }

    bool equalsIgnoreCase(std::string_view lhs, std::string_view rhs) noexcept {
        if (lhs.size() != rhs.size())
            return false;
        for (std::size_t i = 0; i < lhs.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(lhs[i])) != std::tolower(static_cast<unsigned char>(rhs[i])))
                return false;
        }
        return true;
    }

    bool asciiLessIgnoreCase(std::string_view lhs, std::string_view rhs) noexcept {
        const std::size_t n = std::min(lhs.size(), rhs.size());
        for (std::size_t i = 0; i < n; ++i) {
            const int ca = std::tolower(static_cast<unsigned char>(lhs[i]));
            const int cb = std::tolower(static_cast<unsigned char>(rhs[i]));
            if (ca != cb)
                return ca < cb;
        }
        return lhs.size() < rhs.size();
    }

    std::string_view nextSpaceToken(std::string_view& line) noexcept {
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        const std::size_t end = line.find_first_of(" \t");
        if (end == std::string_view::npos) {
            const std::string_view tok = line;
            line                       = {};
            return tok;
        }
        const std::string_view tok = line.substr(0, end);
        line.remove_prefix(end);
        return tok;
    }

    std::string_view nextWsToken(std::string_view& line) noexcept {
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front())) != 0)
            line.remove_prefix(1);
        std::size_t end = 0;
        while (end < line.size() && std::isspace(static_cast<unsigned char>(line[end])) == 0)
            ++end;
        const std::string_view tok = line.substr(0, end);
        line.remove_prefix(end);
        return tok;
    }

    bool isValidPathComponent(std::string_view name) noexcept {
        return !name.empty() && name != "." && name != ".." && name.find('/') == std::string_view::npos && name.find('\0') == std::string_view::npos;
    }

    void scrubString(std::string& secret) noexcept {
        volatile char* ptr = secret.data();
        for (std::size_t i = 0; i < secret.size(); ++i)
            ptr[i] = '\0';
        secret.clear();
    }

} // namespace loaf
