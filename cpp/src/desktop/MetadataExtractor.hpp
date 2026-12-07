#pragma once

#include "qjsonobject.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace loaf {

    struct SColumnDef {
        std::string_view key;
        std::string_view label;
        std::string_view category;
        int              width         = 100;
        bool             quick         = false;
        bool             defaultAsc    = true;
        bool             needsExternal = false;
    };

    class CMetadataExtractor {
      public:
        using TMetadataBatch = std::unordered_map<std::string, std::unordered_map<std::string, std::string>>;

        [[nodiscard]] static std::string metadataCatalogJson();
        [[nodiscard]] static bool        isExtraColumn(std::string_view key);
        [[nodiscard]] static std::string formatPermissionBits(std::uint32_t mode);
        static void populateFromExifObject(const QJsonObject& obj, const std::unordered_set<std::string>& want, std::unordered_map<std::string, std::string>& out);
        [[nodiscard]] static TMetadataBatch extractBatch(const std::vector<std::string>& paths, const std::vector<std::string>& requested);
        [[nodiscard]] static TMetadataBatch extractBatch(const std::vector<std::string>& paths, const std::vector<std::string>& requested, std::function_ref<bool()> cancelled);
        static void                         startExtractBatch(std::vector<std::string> paths, std::vector<std::string> requested, std::function<bool()> cancelled,
                                                              std::move_only_function<void(TMetadataBatch)> onFinished);
    };

} // namespace loaf
