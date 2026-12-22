#pragma once

#include "../utils/StringHash.hpp"
#include "file/Entry.hpp"
#include "file/Sorter.hpp"

#include "qjsonobject.h"
#include "qstring.h"
#include "qvariant.h"

#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace loaf {

    struct SParsedCustomIcon {
        QString kind;
        QString name;
        QString weight;
        QString color;
    };

    class CEntrySerializer {
      public:
        using TStarredSet = std::unordered_set<std::string, SStringHash, std::equal_to<>>;

        [[nodiscard]] static SParsedCustomIcon parseCustomIcon(std::string_view spec);
        [[nodiscard]] static QString           hexEncodePath(const std::string& path);
        [[nodiscard]] static QString           thumbIdFor(const SFileEntry& entry);
        [[nodiscard]] static QString           parentPathString(const std::string& path);
        [[nodiscard]] static QJsonObject       entryToJson(int rowIndex, const SFileEntry& entry, const SDateGroupContext& dateCtx, std::string_view groupBy, bool starred);
        [[nodiscard]] static QVariantMap       entryToVariant(int rowIndex, const SFileEntry& entry, const SDateGroupContext& dateCtx, std::string_view groupBy, bool starred);
        [[nodiscard]] static QString           itemsJsonSlice(const std::vector<EntryPtr>& rows, int start, int count, const SDateGroupContext& dateCtx, std::string_view groupBy,
                                                              const TStarredSet& starredPaths);
        [[nodiscard]] static QVariantList itemsVariantSlice(const std::vector<EntryPtr>& rows, int start, int count, const SDateGroupContext& dateCtx, std::string_view groupBy,
                                                            const TStarredSet& starredPaths);
        [[nodiscard]] static QString      groupsJson(const std::vector<EntryPtr>& visibleRows, const SSortSpec& sortSpec, const SDateGroupContext& dateCtx);
    };

} // namespace loaf
