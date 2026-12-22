#pragma once

#include "../../utils/GuiDispatcher.hpp"
#include "../../utils/StringHash.hpp"
#include "../file/Entry.hpp"

#include "qstring.h"

#include <atomic>
#include <cstdint>
#include <flat_map>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace loaf {

    class CPaneMetadataCache {
      public:
        CPaneMetadataCache();

        [[nodiscard]] int revision() const noexcept {
            return mRevision;
        }

        void                  cancel();
        void                  resetSilent();
        [[nodiscard]] bool    clearAndBump();
        [[nodiscard]] bool    setExtraColumns(const QString& columnsJson);
        [[nodiscard]] QString value(const QString& path, const QString& key) const;
        void                  startExtraction(const std::vector<EntryPtr>& visibleRows, const CGuiDispatcher& dispatcher, std::function<void()> onRevisionChanged);

      private:
        using TMetaRowMap = std::flat_map<std::string, std::string, std::less<>>;
        using TMetaMap    = std::unordered_map<std::string, TMetaRowMap, SStringHash, std::equal_to<>>;

        std::vector<std::string>                    mExtraColumns;
        TMetaMap                                    mEntryMeta;
        int                                         mRevision = 0;
        std::shared_ptr<std::atomic<std::uint64_t>> mGeneration;
    };

} // namespace loaf
