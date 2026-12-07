#pragma once

#include "../desktop/MimeMatcher.hpp"
#include "../desktop/portal/PortalFilter.hpp"
#include "file/FileEntry.hpp"

#include "qstring.h"

#include <optional>

namespace loaf {

    class CPickerFilter {
      public:
        void               setRules(const QString& filterJson, bool directoriesOnly);
        [[nodiscard]] bool matches(const SFileEntry& entry) const;

      private:
        bool                              mDirectoriesOnly = false;
        std::optional<portal::SFilter>    mFilter;
        std::optional<CMimeFilterMatcher> mMimeMatcher;
    };

} // namespace loaf
