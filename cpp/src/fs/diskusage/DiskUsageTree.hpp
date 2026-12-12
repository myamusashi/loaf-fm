#pragma once

#include "qjsonarray.h"
#include "qjsonobject.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace loaf {

    inline constexpr std::size_t kDiskUsageMaxRingDepth       = 3;
    inline constexpr std::size_t kDiskUsageMaxRingSegments    = 96;
    inline constexpr std::size_t kDiskUsageMaxChildrenPerRing = 24;
    inline constexpr double      kDiskUsageMinArcFraction     = 0.012;
    inline constexpr std::size_t kDiskUsageMaxListEntries     = 500;

    struct SDiskNode {
        std::size_t                id             = 0;
        std::optional<std::size_t> parent         = std::nullopt;
        std::string                name           = {};
        std::string                path           = {};
        bool                       isDir          = false;
        std::uint64_t              allocatedBytes = 0;
        std::uint64_t              logicalBytes   = 0;
        std::uint64_t              fileCount      = 0;
        std::uint64_t              dirCount       = 0;
        std::vector<std::size_t>   children       = {};
        bool                       hasError       = false;
    };

    struct SDiskScanTree {
        std::string                        rootPath;
        std::string                        mountPoint;
        std::string                        fsType;
        std::uint64_t                      fsTotalBytes = 0;
        std::uint64_t                      fsFreeBytes  = 0;
        std::string                        status;
        std::uint64_t                      errorCount = 0;
        std::string                        errorMessage;
        std::vector<SDiskNode>             nodes;

        [[nodiscard]] static std::string   displayName(const std::filesystem::path& path);
        [[nodiscard]] static SDiskScanTree failed(const std::filesystem::path& root, std::string message);

        [[nodiscard]] QJsonObject          focusJson(std::uint64_t scanId, std::size_t requestedId) const;

      private:
        [[nodiscard]] QJsonArray buildBreadcrumbs(std::size_t nodeId) const;
        [[nodiscard]] QJsonArray buildEntries(const SDiskNode& focus, std::uint64_t totalAlloc) const;
        [[nodiscard]] QJsonArray buildRings(const SDiskNode& focus) const;
        void pushRingChildren(std::size_t parentId, std::uint64_t rootTotal, std::size_t depth, double spanStart, double spanEnd, std::optional<int> inheritedSlot,
                              QJsonArray& out) const;
    };

} // namespace loaf
