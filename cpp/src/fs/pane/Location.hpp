#pragma once

#include "qstring.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    enum class ELocationKind {
        Dir,
        Trash,
        Recent,
        Starred,
        Search,
        Archive,
        Mtp,
        Adb,
    };

    struct SPaneLocation {
        ELocationKind                                     kind = ELocationKind::Dir;
        std::filesystem::path                             path;
        std::string                                       inner;
        std::string                                       query;
        bool                                              searchContents = false;

        [[nodiscard]] static std::optional<SPaneLocation> parse(std::string_view raw);
        [[nodiscard]] std::string                         toString() const;
        [[nodiscard]] QString                             kindName() const;
        [[nodiscard]] QString                             displayName() const;
        [[nodiscard]] bool                                isReadOnly() const;
        [[nodiscard]] bool                                isRemote() const;
        [[nodiscard]] std::optional<SPaneLocation>        parentLocation() const;
        [[nodiscard]] QString                             breadcrumbsJson() const;

        bool                                              operator==(const SPaneLocation&) const = default;
    };

    class CPaneHistory {
      public:
        static constexpr std::size_t                      kMaxHistory = 100;

        [[nodiscard]] bool                                canGoBack() const noexcept;
        [[nodiscard]] bool                                canGoForward() const noexcept;

        void                                              push(const SPaneLocation& current);
        [[nodiscard]] std::optional<SPaneLocation>        goBack(const SPaneLocation& current);
        [[nodiscard]] std::optional<SPaneLocation>        goForward(const SPaneLocation& current);

        void                                              rememberSearchOrigin(const SPaneLocation& current);
        [[nodiscard]] const std::optional<SPaneLocation>& searchOrigin() const noexcept;
        [[nodiscard]] std::optional<SPaneLocation>        takeSearchOrigin();

        [[nodiscard]] QString                             toStateJson(const SPaneLocation& current) const;
        [[nodiscard]] bool                                restoreStateJson(const QString& json, std::optional<SPaneLocation>& outLocation);

      private:
        std::vector<SPaneLocation>   mBack;
        std::vector<SPaneLocation>   mForward;
        std::optional<SPaneLocation> mSearchOrigin;
    };

} // namespace loaf
