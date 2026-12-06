#pragma once

#include "file_entry.hpp"
#include "file_sorter.hpp"

#include "qjsonobject.h"
#include "qstring.h"
#include "qvariant.h"

#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    class CEntrySerializer {
      public:
        [[nodiscard]] static QString     hexEncodePath(const std::string& path);
        [[nodiscard]] static QString     thumbIdFor(const SFileEntry& entry);
        [[nodiscard]] static QString     parentPathString(const std::string& path);
        [[nodiscard]] static QJsonObject entryToJson(int rowIndex, const SFileEntry& entry, const SDateGroupContext& dateCtx, std::string_view groupBy, bool starred);
        [[nodiscard]] static QVariantMap entryToVariant(int rowIndex, const SFileEntry& entry, const SDateGroupContext& dateCtx, std::string_view groupBy, bool starred);
        [[nodiscard]] static QString     groupsJson(const std::vector<EntryPtr>& visibleRows, const SSortSpec& sortSpec, const SDateGroupContext& dateCtx);
    };

} // namespace loaf
