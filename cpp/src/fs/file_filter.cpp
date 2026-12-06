#include "file_filter.hpp"

#include "qstring.h"

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace loaf {

    namespace {

        [[nodiscard]] constexpr std::size_t utf8CodepointLen(std::string_view s, std::size_t idx) noexcept {
            const unsigned char b   = static_cast<unsigned char>(s[idx]);
            std::size_t         len = 1;
            if ((b & 0x80U) == 0U)
                len = 1;
            else if ((b & 0xE0U) == 0xC0U)
                len = 2;
            else if ((b & 0xF0U) == 0xE0U)
                len = 3;
            else if ((b & 0xF8U) == 0xF0U)
                len = 4;
            return (idx + len <= s.size()) ? len : 1;
        }

        [[nodiscard]] bool globMatchUtf8ZeroAlloc(std::string_view pattern, std::string_view text) noexcept {
            std::size_t pi   = 0;
            std::size_t ti   = 0;
            std::size_t star = std::string_view::npos;
            std::size_t mti  = 0;
            while (ti < text.size()) {
                if (pi < pattern.size() && pattern[pi] == '?') {
                    ++pi;
                    ti += utf8CodepointLen(text, ti);
                } else if (pi < pattern.size() && pattern[pi] == '*') {
                    star = pi++;
                    mti  = ti;
                } else if (pi < pattern.size() && pattern[pi] == text[ti]) {
                    ++pi;
                    ++ti;
                } else if (star != std::string_view::npos) {
                    pi = star + 1;
                    mti += utf8CodepointLen(text, mti);
                    ti = mti;
                } else {
                    return false;
                }
            }
            while (pi < pattern.size() && pattern[pi] == '*')
                ++pi;
            return pi == pattern.size();
        }

        bool matchCharClass(std::string_view pattern, std::size_t& pi, char ch) {
            if (pi >= pattern.size() || pattern[pi] != '[')
                return false;
            std::size_t pos    = pi + 1;
            bool        negate = false;
            if (pos < pattern.size() && (pattern[pos] == '!' || pattern[pos] == '^')) {
                negate = true;
                ++pos;
            }
            bool        matched = false;
            bool        first   = true;
            std::size_t close   = std::string_view::npos;
            while (pos < pattern.size()) {
                if (pattern[pos] == ']' && !first) {
                    close = pos;
                    break;
                }
                first = false;
                if (pos + 2 < pattern.size() && pattern[pos + 1] == '-' && pattern[pos + 2] != ']') {
                    if (ch >= pattern[pos] && ch <= pattern[pos + 2])
                        matched = true;
                    pos += 3;
                } else {
                    if (ch == pattern[pos])
                        matched = true;
                    ++pos;
                }
            }
            if (close == std::string_view::npos)
                return false;
            pi = close + 1;
            return negate ? !matched : matched;
        }

        std::optional<std::pair<std::uint8_t, std::uint64_t>> parseSizeFilter(std::string_view filterLower) noexcept {
            std::uint8_t     op = 0;
            std::string_view rest;
            if (filterLower.starts_with(">=")) {
                op   = 0;
                rest = filterLower.substr(2);
            } else if (filterLower.starts_with("<=")) {
                op   = 1;
                rest = filterLower.substr(2);
            } else if (filterLower.starts_with('>')) {
                op   = 2;
                rest = filterLower.substr(1);
            } else if (filterLower.starts_with('<')) {
                op   = 3;
                rest = filterLower.substr(1);
            } else {
                return std::nullopt;
            }

            while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front())) != 0)
                rest.remove_prefix(1);

            std::size_t split = 0;
            while (split < rest.size() && (std::isdigit(static_cast<unsigned char>(rest[split])) != 0 || rest[split] == '.'))
                ++split;
            if (split == 0)
                return std::nullopt;

            double     num = 0.0;
            const auto res = std::from_chars(rest.data(), rest.data() + split, num);
            if (res.ec != std::errc{} || res.ptr != rest.data() + split)
                return std::nullopt;

            std::string_view unit = rest.substr(split);
            while (!unit.empty() && std::isspace(static_cast<unsigned char>(unit.front())) != 0)
                unit.remove_prefix(1);
            while (!unit.empty() && std::isspace(static_cast<unsigned char>(unit.back())) != 0)
                unit.remove_suffix(1);

            double mult = 0.0;
            if (unit.empty() || unit == "b")
                mult = 1.0;
            else if (unit == "k" || unit == "kb" || unit == "kib")
                mult = 1024.0;
            else if (unit == "m" || unit == "mb" || unit == "mib")
                mult = 1024.0 * 1024.0;
            else if (unit == "g" || unit == "gb" || unit == "gib")
                mult = 1024.0 * 1024.0 * 1024.0;
            else if (unit == "t" || unit == "tb" || unit == "tib")
                mult = 1024.0 * 1024.0 * 1024.0 * 1024.0;
            else
                return std::nullopt;

            const double scaled = num * mult;
            if (!std::isfinite(scaled) || scaled < 0.0 || scaled >= 18446744073709551616.0)
                return std::nullopt;
            return std::pair{op, static_cast<std::uint64_t>(scaled)};
        }

        [[nodiscard]] constexpr bool isAsciiSpace(unsigned char c) noexcept {
            return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
        }

    } // namespace

    bool SCompiledFilter::matches(const SFileEntry& entry, bool showHidden) const noexcept {
        if (entry.isHidden && !showHidden && !allowDotHidden)
            return false;
        switch (mode) {
            case EMode::Empty: return true;
            case EMode::Size:
                if (entry.isDir)
                    return false;
                switch (sizeOp) {
                    case 0: return entry.size >= sizeThreshold;
                    case 1: return entry.size <= sizeThreshold;
                    case 2: return entry.size > sizeThreshold;
                    case 3: return entry.size < sizeThreshold;
                    default: return false;
                }
            case EMode::Glob: return globMatchUtf8ZeroAlloc(pattern, entry.nameLower);
            case EMode::Substring: return entry.nameLower.find(pattern) != std::string::npos;
        }
        return false;
    }

    std::string CFileFilter::lowerFilter(std::string_view filter) {
        bool allAscii = true;
        for (const char c : filter) {
            if (static_cast<unsigned char>(c) >= 0x80U) {
                allAscii = false;
                break;
            }
        }
        if (!allAscii)
            return QString::fromUtf8(filter.data(), static_cast<qsizetype>(filter.size())).trimmed().toLower().toStdString();

        while (!filter.empty() && isAsciiSpace(static_cast<unsigned char>(filter.front())))
            filter.remove_prefix(1);
        while (!filter.empty() && isAsciiSpace(static_cast<unsigned char>(filter.back())))
            filter.remove_suffix(1);
        std::string out;
        out.resize(filter.size());
        for (std::size_t i = 0; i < filter.size(); ++i) {
            const auto c = static_cast<unsigned char>(filter[i]);
            out[i]       = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
        }
        return out;
    }

    SCompiledFilter CFileFilter::compile(std::string_view filterLower) noexcept {
        SCompiledFilter compiled;
        compiled.allowDotHidden = filterLower.starts_with('.');
        compiled.pattern        = filterLower;
        if (filterLower.empty()) {
            compiled.mode = SCompiledFilter::EMode::Empty;
            return compiled;
        }
        if (const auto sz = parseSizeFilter(filterLower); sz.has_value()) {
            compiled.mode          = SCompiledFilter::EMode::Size;
            compiled.sizeOp        = sz->first;
            compiled.sizeThreshold = sz->second;
            return compiled;
        }
        if (filterLower.find('*') != std::string_view::npos || filterLower.find('?') != std::string_view::npos) {
            compiled.mode = SCompiledFilter::EMode::Glob;
            return compiled;
        }
        compiled.mode = SCompiledFilter::EMode::Substring;
        return compiled;
    }

    bool CFileFilter::visible(const SFileEntry& entry, bool showHidden, std::string_view filterLower) {
        return compile(filterLower).matches(entry, showHidden);
    }

    bool CFileFilter::fnmatchGlob(std::string_view pattern, std::string_view text) {
        std::size_t pi      = 0;
        std::size_t ti      = 0;
        std::size_t starPat = std::string_view::npos;
        std::size_t starTxt = 0;

        while (ti < text.size()) {
            if (pi < pattern.size() && pattern[pi] == '*') {
                while (pi < pattern.size() && pattern[pi] == '*')
                    ++pi;
                starPat = pi;
                starTxt = ti;
            } else if (pi < pattern.size() && pattern[pi] == '?') {
                ++pi;
                ++ti;
            } else if (pi < pattern.size() && pattern[pi] == '[') {
                std::size_t nextPi = pi;
                if (matchCharClass(pattern, nextPi, text[ti])) {
                    pi = nextPi;
                    ++ti;
                } else if (nextPi == pi && text[ti] == '[') {
                    ++pi;
                    ++ti;
                } else if (starPat != std::string_view::npos) {
                    pi = starPat;
                    ti = ++starTxt;
                } else {
                    return false;
                }
            } else if (pi < pattern.size() && pattern[pi] == text[ti]) {
                ++pi;
                ++ti;
            } else if (starPat != std::string_view::npos) {
                pi = starPat;
                ti = ++starTxt;
            } else {
                return false;
            }
        }
        while (pi < pattern.size() && pattern[pi] == '*')
            ++pi;
        return pi == pattern.size();
    }

} // namespace loaf
