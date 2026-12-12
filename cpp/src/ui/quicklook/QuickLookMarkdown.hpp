#pragma once

#include "qstring.h"
#include "qvariant.h"

namespace loaf {

    struct SQuickLookMarkdownResult {
        QString      html;
        QVariantList properties;
    };

    [[nodiscard]] SQuickLookMarkdownResult renderQuickLookMarkdown(const QString& src, const QVariantMap& colors);

} // namespace loaf
