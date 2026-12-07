#pragma once

#include "qmimedatabase.h"
#include "qstring.h"
#include "qstringlist.h"

namespace loaf {

    class CMimeFilterMatcher {
      public:
        explicit CMimeFilterMatcher(const QStringList& mimeTypes);

        [[nodiscard]] bool matches(const QString& fileName) const;

      private:
        QMimeDatabase mMimeDb;
        QStringList   mAcceptedNames;
    };

} // namespace loaf
