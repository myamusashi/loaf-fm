#pragma once

#include "../core/Error.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace loaf {

    class CCustomIconStore {
      public:
        [[nodiscard]] static std::unordered_map<std::string, std::string> snapshot();
        [[nodiscard]] static std::optional<std::string>                   get(std::string_view path);
        [[nodiscard]] static std::optional<std::string>                   spec(std::string_view path);
        [[nodiscard]] static TResult<void>                                setSpec(std::string_view path, std::string_view specJson);
        [[nodiscard]] static TResult<void>                                set(std::string_view path, const std::filesystem::path& imagePath);
        static void                                                       moved(std::string_view fromPath, std::string_view toPath);
        static void                                                       clear(std::string_view path);

        // Pure helper exposed for unit testing.
        [[nodiscard]] static TResult<std::filesystem::path> storeCopy(const std::filesystem::path& dir, std::string_view path, const std::filesystem::path& imagePath);
    };

} // namespace loaf
