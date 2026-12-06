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

        bool globMatchUtf8(std::string_view pattern, std::string_view text) {
            const QString p    = QString::fromUtf8(pattern.data(), static_cast<qsizetype>(pattern.size()));
            const QString t    = QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
            qsizetype     pi   = 0;
            qsizetype     ti   = 0;
            qsizetype     star = -1;
            qsizetype     mti  = 0;
            while (ti < t.size()) {
                if (pi < p.size() && (p[pi] == QLatin1Char('?') || p[pi] == t[ti])) {
                    ++pi;
                    ++ti;
                } else if (pi < p.size() && p[pi] == QLatin1Char('*')) {
                    star = pi++;
                    mti  = ti;
                } else if (star >= 0) {
                    pi = star + 1;
                    ti = ++mti;
                } else {
                    return false;
                }
            }
            while (pi < p.size() && p[pi] == QLatin1Char('*'))
                ++pi;
            return pi == p.size();
        }

        std::optional<std::pair<std::uint8_t, std::uint64_t>> parseSizeFilter(std::string_view filterLower) {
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

    } // namespace

    std::string CFileFilter::lowerFilter(std::string_view filter) {
        return QString::fromUtf8(filter.data(), static_cast<qsizetype>(filter.size())).trimmed().toLower().toStdString();
    }

    bool CFileFilter::visible(const SFileEntry& entry, bool showHidden, std::string_view filterLower) {
        if (entry.isHidden && !showHidden && !filterLower.starts_with('.'))
            return false;
        if (filterLower.empty())
            return true;
        if (const auto sz = parseSizeFilter(filterLower); sz.has_value()) {
            if (entry.isDir)
                return false;
            switch (sz->first) {
                case 0: return entry.size >= sz->second;
                case 1: return entry.size <= sz->second;
                case 2: return entry.size > sz->second;
                case 3: return entry.size < sz->second;
                default: return false;
            }
        }
        if (filterLower.find('*') != std::string_view::npos || filterLower.find('?') != std::string_view::npos)
            return globMatchUtf8(filterLower, entry.nameLower);
        return entry.nameLower.find(filterLower) != std::string::npos;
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
