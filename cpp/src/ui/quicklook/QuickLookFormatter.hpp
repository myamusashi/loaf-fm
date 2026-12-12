#pragma once

#include "qstring.h"
#include "qvariant.h"

namespace loaf {

    struct SQuickLookFormatted {
        QString      html;
        QVariantList properties;
    };

    class CQuickLookFormatter {
      public:
        [[nodiscard]] static SQuickLookFormatted format(const QString& text, const QString& kind, const QString& language, bool lowPower, const QVariantMap& colors);
        [[nodiscard]] static QString             formatHtml(const QString& text, const QString& kind, const QString& language, bool lowPower, const QVariantMap& colors);
    };

} // namespace loaf
