#pragma once

#include "qstring.h"
#include "qstringview.h"
#include "qvariant.h"

namespace loaf {

    void                  appendEscapedQuickLookHtml(QString& out, QStringView text);
    [[nodiscard]] QString escapeQuickLookHtml(QStringView text);
    [[nodiscard]] QString formatQuickLookCodeHtml(const QString& text, const QString& language, bool showLineNumbers, bool lowPower, const QVariantMap& colors);

} // namespace loaf
