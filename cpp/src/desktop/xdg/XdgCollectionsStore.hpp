#pragma once

#include "../../core/Error.hpp"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace loaf {

    struct SBookmark {
        std::string                                        uri;
        std::string                                        label;

        [[nodiscard]] std::optional<std::filesystem::path> path() const;
        [[nodiscard]] std::string                          displayName() const;
        bool                                               operator==(const SBookmark&) const = default;
    };

    class CXdgCollectionsStore {
      public:
        [[nodiscard]] static std::filesystem::path                                      bookmarksFile();
        [[nodiscard]] static std::vector<SBookmark>                                     parseBookmarks(std::string_view content);
        [[nodiscard]] static std::string                                                formatBookmarks(const std::vector<SBookmark>& list);
        [[nodiscard]] static std::vector<SBookmark>                                     bookmarks();
        [[nodiscard]] static std::string                                                uriFor(const std::filesystem::path& path);
        [[nodiscard]] static TResult<void>                                              addBookmark(const std::filesystem::path& path);
        [[nodiscard]] static TResult<void>                                              removeBookmark(const std::filesystem::path& path);
        [[nodiscard]] static TResult<void>                                              renameBookmark(const std::filesystem::path& path, std::string_view label);
        [[nodiscard]] static TResult<void>                                              moveBookmark(const std::filesystem::path& path, std::size_t to);

        [[nodiscard]] static std::filesystem::path                                      recentFile();
        [[nodiscard]] static std::vector<std::pair<std::filesystem::path, std::string>> parseRecent(std::string_view content);
        [[nodiscard]] static std::vector<std::filesystem::path>                         recentFiles(std::size_t limit);
        [[nodiscard]] static std::string addRecentIn(std::string_view content, const std::filesystem::path& path, std::string_view mime, std::string_view nowIso);
        static void                      addRecent(const std::filesystem::path& path, std::string_view mime);

        [[nodiscard]] static std::vector<std::filesystem::path> starred();
        [[nodiscard]] static TResult<void>                      setStarred(const std::filesystem::path& path, bool on);
    };

} // namespace loaf
