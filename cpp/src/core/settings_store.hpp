#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    class CSettingsStore {
      public:
        static std::optional<std::string> get(std::string_view key);
        static std::string                getOr(std::string_view key, std::string_view defaultValue);
        static bool                       getBool(std::string_view key, bool defaultValue);
        static void                       set(std::string_view key, std::string_view value);
        static void                       setBool(std::string_view key, bool value);

        static void                       recordVisit(std::string_view path);
        static std::vector<std::string>   frequent(std::size_t limit);
    };

} // namespace loaf
