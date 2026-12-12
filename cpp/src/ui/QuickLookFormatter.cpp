#include "QuickLookFormatter.hpp"

#include "QuickLookHighlighter.hpp"
#include "QuickLookMarkdown.hpp"

namespace loaf {

    SQuickLookFormatted CQuickLookFormatter::format(const QString& text, const QString& kind, const QString& language, bool lowPower, const QVariantMap& colors) {
        if (kind != QLatin1StringView("text") && kind != QLatin1StringView("archive"))
            return {};
        if (language == QLatin1StringView("markdown")) {
            auto md = renderQuickLookMarkdown(text, colors);
            return {std::move(md.html), std::move(md.properties)};
        }
        if (kind == QLatin1StringView("archive"))
            return {formatQuickLookCodeHtml(text, QStringLiteral("text"), false, lowPower, colors), {}};
        const bool isCode = !language.isEmpty() && language != QLatin1StringView("text") && language != QLatin1StringView("markdown");
        if (isCode)
            return {formatQuickLookCodeHtml(text, language, true, lowPower, colors), {}};

        QString plain = escapeQuickLookHtml(text);
        plain.replace(QLatin1Char('\n'), QLatin1StringView("<br>"));
        return {std::move(plain), {}};
    }

    QString CQuickLookFormatter::formatHtml(const QString& text, const QString& kind, const QString& language, bool lowPower, const QVariantMap& colors) {
        return format(text, kind, language, lowPower, colors).html;
    }

} // namespace loaf
