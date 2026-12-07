#include "PortalFilter.hpp"

#include "../../core/Util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qstring.h"

#include <algorithm>
#include <format>

namespace loaf::portal {

    namespace {

        std::string normalizeGlob(std::string_view pattern) {
            std::string out;
            out.reserve(pattern.size());
            for (std::size_t i = 0; i < pattern.size(); ++i) {
                if (pattern[i] == '\\' && i + 1 < pattern.size() && pattern[i + 1] == '.') {
                    out.push_back('.');
                    ++i;
                } else {
                    out.push_back(pattern[i]);
                }
            }
            if (out.starts_with(".*"))
                out = "*" + out.substr(2);
            if (out == "*.*")
                out = "*";
            return out;
        }

        std::optional<std::string> globExtension(std::string_view pattern) {
            if (!pattern.starts_with("*."))
                return std::nullopt;
            const std::string_view rest = pattern.substr(2);
            if (rest.empty())
                return std::nullopt;

            std::string suffix;
            suffix.reserve(rest.size());
            for (std::size_t i = 0; i < rest.size(); ++i) {
                const char ch = rest[i];
                if (ch == '*' || ch == '?' || ch == '/' || ch == '\0' || ch == ']')
                    return std::nullopt;
                if (ch == '[') {
                    std::optional<char> classChar;
                    bool                closed = false;
                    for (++i; i < rest.size(); ++i) {
                        const char c = rest[i];
                        if (c == ']') {
                            closed = true;
                            break;
                        }
                        if (c == '!' || c == '^' || c == '-' || c == '*' || c == '?' || c == '/' || c == '\0')
                            return std::nullopt;
                        if (!classChar)
                            classChar = c;
                        else if (*classChar != c)
                            return std::nullopt;
                    }
                    if (!closed || !classChar)
                        return std::nullopt;
                    suffix.push_back(*classChar);
                } else {
                    suffix.push_back(ch);
                }
            }
            if (suffix.empty() || suffix.front() == '.' || suffix.back() == '.')
                return std::nullopt;
            return "." + suffix;
        }

        [[nodiscard]] constexpr char toAsciiLowerChar(char c) noexcept {
            const auto uc = static_cast<unsigned char>(c);
            return (uc >= 'A' && uc <= 'Z') ? static_cast<char>(uc + ('a' - 'A')) : c;
        }

        // Pattern is pre-lowercased by SFilterPattern::create; lowercase text bytes on the fly.
        bool globMatchLower(std::string_view pattern, std::string_view text) noexcept {
            std::size_t pi    = 0;
            std::size_t ti    = 0;
            std::size_t starP = std::string_view::npos;
            std::size_t starT = 0;
            while (ti < text.size()) {
                const char tc = toAsciiLowerChar(text[ti]);
                if (pi < pattern.size() && pattern[pi] == '*') {
                    starP = pi++;
                    starT = ti;
                } else if (pi < pattern.size() && pattern[pi] == '?') {
                    ++pi;
                    ++ti;
                } else if (pi < pattern.size() && pattern[pi] == '[') {
                    const std::size_t close = pattern.find(']', pi + 1);
                    if (close == std::string_view::npos) {
                        if (pattern[pi] == tc) {
                            ++pi;
                            ++ti;
                        } else if (starP != std::string_view::npos) {
                            pi = starP + 1;
                            ti = ++starT;
                        } else {
                            return false;
                        }
                    } else {
                        std::size_t idx    = pi + 1;
                        bool        negate = false;
                        if (idx < close && (pattern[idx] == '!' || pattern[idx] == '^')) {
                            negate = true;
                            ++idx;
                        }
                        bool matched = false;
                        while (idx < close) {
                            if (idx + 2 < close && pattern[idx + 1] == '-') {
                                if (tc >= pattern[idx] && tc <= pattern[idx + 2])
                                    matched = true;
                                idx += 3;
                            } else {
                                if (tc == pattern[idx])
                                    matched = true;
                                ++idx;
                            }
                        }
                        if (negate)
                            matched = !matched;
                        if (matched) {
                            pi = close + 1;
                            ++ti;
                        } else if (starP != std::string_view::npos) {
                            pi = starP + 1;
                            ti = ++starT;
                        } else {
                            return false;
                        }
                    }
                } else if (pi < pattern.size() && pattern[pi] == tc) {
                    ++pi;
                    ++ti;
                } else if (starP != std::string_view::npos) {
                    pi = starP + 1;
                    ti = ++starT;
                } else {
                    return false;
                }
            }
            while (pi < pattern.size() && pattern[pi] == '*')
                ++pi;
            return pi == pattern.size();
        }

    } // namespace

    SFilterPattern SFilterPattern::create(EFilterKind kind, std::string_view pattern) {
        if (kind == EFilterKind::Glob)
            return {kind, toLowerCopy(normalizeGlob(pattern))};
        return {kind, std::string(pattern)};
    }

    std::optional<SFilter> SFilter::fromJson(const QJsonValue& value) {
        if (!value.isObject())
            return std::nullopt;
        const QJsonObject obj     = value.toObject();
        const QJsonValue  nameVal = obj.value(QStringLiteral("name"));
        const QJsonValue  patsVal = obj.value(QStringLiteral("patterns"));
        if (!nameVal.isString() || !patsVal.isArray())
            return std::nullopt;

        std::vector<SFilterPattern> patterns;
        for (const QJsonValue& entryVal : patsVal.toArray()) {
            if (!entryVal.isArray())
                return std::nullopt;
            const QJsonArray entry = entryVal.toArray();
            if (entry.size() < 2 || !entry.at(0).isString() || !entry.at(1).isString())
                return std::nullopt;
            const QString kindStr = entry.at(0).toString();
            EFilterKind   kind    = EFilterKind::Glob;
            if (kindStr == QLatin1StringView("glob"))
                kind = EFilterKind::Glob;
            else if (kindStr == QLatin1StringView("mime"))
                kind = EFilterKind::MimeType;
            else
                return std::nullopt;
            patterns.push_back(SFilterPattern::create(kind, entry.at(1).toString().toStdString()));
        }
        return SFilter{nameVal.toString().toStdString(), std::move(patterns)};
    }

    std::optional<SFilter> SFilter::parse(std::string_view json) {
        if (json.empty())
            return std::nullopt;
        QJsonParseError     err{};
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(json.data(), static_cast<qsizetype>(json.size())), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject())
            return std::nullopt;
        return fromJson(doc.object());
    }

    bool SFilter::matches(std::string_view fileName, std::function_ref<bool(std::string_view, const SFilter&)> mimeMatches) const {
        if (patterns.empty())
            return true;
        bool hasMime = false;
        for (const SFilterPattern& p : patterns) {
            if (p.kind == EFilterKind::Glob) {
                if (globMatchLower(p.pattern, fileName))
                    return true;
            } else if (p.kind == EFilterKind::MimeType) {
                hasMime = true;
            }
        }
        return hasMime && mimeMatches(fileName, *this);
    }

    bool SFilter::isCatchAll() const {
        return patterns.empty() || std::ranges::all_of(patterns, [](const SFilterPattern& p) { return p.kind == EFilterKind::Glob && p.pattern == "*"; });
    }

    std::vector<std::string> SFilter::extensions() const {
        std::vector<std::string> out;
        for (const SFilterPattern& p : patterns) {
            if (p.kind != EFilterKind::Glob)
                continue;
            if (auto ext = globExtension(p.pattern)) {
                if (std::ranges::find(out, *ext) == out.end())
                    out.push_back(std::move(*ext));
            }
        }
        return out;
    }

    std::string pathToFileUri(const std::filesystem::path& path) {
        const std::string bytes = path.native();
        std::string       uri;
        uri.reserve(bytes.size() + 7);
        uri += "file://";
        for (const char raw : bytes) {
            const auto b = static_cast<unsigned char>(raw);
            if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') || b == '-' || b == '.' || b == '_' || b == '~' || b == '/') {
                uri.push_back(static_cast<char>(b));
            } else {
                uri += std::format("%{:02X}", b);
            }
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

        const auto hexVal = [](char c) -> int {
            if (c >= '0' && c <= '9')
                return c - '0';
            if (c >= 'a' && c <= 'f')
                return 10 + (c - 'a');
            if (c >= 'A' && c <= 'F')
                return 10 + (c - 'A');
            return -1;
        };

        std::string out;
        out.reserve(rest.size());
        for (std::size_t i = 0; i < rest.size();) {
            if (rest[i] == '%' && i + 2 < rest.size()) {
                const int hi = hexVal(rest[i + 1]);
                const int lo = hexVal(rest[i + 2]);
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

} // namespace loaf::portal
