#pragma once

#include "../core/Error.hpp"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    [[nodiscard]] std::optional<std::string>         readTextFile(const std::filesystem::path& path);
    [[nodiscard]] TResult<void>                      writeAtomic(const std::filesystem::path& path, std::span<const std::byte> data);
    [[nodiscard]] TResult<void>                      writeAtomic(const std::filesystem::path& path, std::string_view data);

    [[nodiscard]] std::filesystem::path              homeDir();
    [[nodiscard]] std::filesystem::path              configHome();
    [[nodiscard]] std::filesystem::path              dataHome();
    [[nodiscard]] std::filesystem::path              cacheHome();
    [[nodiscard]] std::vector<std::filesystem::path> dataDirs();
    [[nodiscard]] std::filesystem::path              gvfsRootDir();

} // namespace loaf
