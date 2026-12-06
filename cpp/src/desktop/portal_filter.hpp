#pragma once

#include "qjsonvalue.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf::portal {

    enum class EFilterKind {
        Glob,
        MimeType,
    };

    struct SFilterPattern {
        EFilterKind                         kind = EFilterKind::Glob;
        std::string                         pattern;

        [[nodiscard]] static SFilterPattern create(EFilterKind kind, std::string_view pattern);
        bool                                operator==(const SFilterPattern&) const = default;
    };

    struct SFilter {
        std::string                                 name;
        std::vector<SFilterPattern>                 patterns;

        [[nodiscard]] static std::optional<SFilter> fromJson(const QJsonValue& value);
        [[nodiscard]] static std::optional<SFilter> parse(std::string_view json);
        [[nodiscard]] bool                          matches(std::string_view fileName, const std::function<bool(std::string_view, const SFilter&)>& mimeMatches) const;
        [[nodiscard]] bool                          isCatchAll() const;
        [[nodiscard]] std::vector<std::string>      extensions() const;
        bool                                        operator==(const SFilter&) const = default;
    };

    [[nodiscard]] std::string                          pathToFileUri(const std::filesystem::path& path);
    [[nodiscard]] std::optional<std::filesystem::path> fileUriToPath(std::string_view uri);

} // namespace loaf::portal
