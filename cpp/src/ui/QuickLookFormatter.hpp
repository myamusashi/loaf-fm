#pragma once

#include "qstring.h"
#include "qvariant.h"

namespace loaf {

    class CQuickLookFormatter {
      public:
        [[nodiscard]] static QString formatHtml(const QString& text, const QString& kind, const QString& language, bool lowPower, const QVariantMap& colors);
    };

} // namespace loaf
