#pragma once

#include "../../core/Error.hpp"
#include "DiskUsageTree.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>

namespace loaf {

    // On-demand single-filesystem disk usage scanner.
    // Measures allocated file blocks (st_blocks * 512) while deduplicating hard links
    // per (dev, ino) and skipping symlinks and cross-filesystem / nested mount points.
    class CDiskUsageScanner {
      public:
        using TProgressCallback = std::function_ref<void(std::uint64_t items, std::uint64_t allocatedBytes, std::uint64_t logicalBytes, const std::filesystem::path& current)>;

        [[nodiscard]] static bool                            isSupportedTarget(const std::filesystem::path& path);
        [[nodiscard]] static TResult<std::filesystem::path>  validateTarget(const std::filesystem::path& path);
        [[nodiscard]] static std::unordered_set<std::string> nestedMountPoints(const std::filesystem::path& root, std::string_view mountsContent);

        [[nodiscard]] static std::optional<SDiskScanTree>    scanTree(const std::filesystem::path& root, std::function_ref<bool()> cancelled, TProgressCallback progress);
    };

} // namespace loaf
