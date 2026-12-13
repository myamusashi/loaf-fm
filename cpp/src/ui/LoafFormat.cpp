#include "LoafFormat.hpp"

#include "quicklook/Formatter.hpp"

#include "qcoreapplication.h"
#include "qdatetime.h"
#include "qfontmetrics.h"
#include "qjsengine.h"
#include "qlocale.h"
#include "qpointer.h"
#include "qqmlengine.h"
#include "qtextlayout.h"
#include "qtextoption.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace loaf {

    namespace {

        constexpr qsizetype     kMaxExtensionLength = 16;

        [[nodiscard]] qsizetype extensionStartIndex(QStringView name, bool isDir) noexcept {
            if (isDir || name.isEmpty())
                return -1;
            const qsizetype slash     = name.lastIndexOf(QLatin1Char('/'));
            const qsizetype baseStart = slash + 1;
            const qsizetype dot       = name.lastIndexOf(QLatin1Char('.'));
            if (dot <= baseStart || dot + 1 >= name.size())
                return -1;

            const QStringView extPart = name.sliced(dot + 1);
            if (extPart.size() > kMaxExtensionLength)
                return -1;
            for (const QChar ch : extPart) {
                if (ch.isSpace())
                    return -1;
            }

            // Preserve compound .tar.<ext> archive extensions when a non-empty stem precedes .tar.
            if (dot - baseStart > 4 && name.sliced(dot - 4, 4).compare(QLatin1StringView(".tar"), Qt::CaseInsensitive) == 0) {
                const qsizetype tarDot = dot - 4;
                if (tarDot > baseStart && (name.size() - tarDot - 1) <= kMaxExtensionLength)
                    return tarDot;
            }
            return dot;
        }

        // Returns the character offset where the final visible line starts when text overflows maxLines, or std::nullopt if it fits.
        [[nodiscard]] std::optional<qsizetype> overflowLastLineStart(const QString& text, const QFont& font, qreal maxWidth, int maxLines) {
            QTextLayout layout(text, font);
            QTextOption option;
            option.setWrapMode(QTextOption::WrapAnywhere);
            layout.setTextOption(option);
            layout.beginLayout();

            qsizetype lastLineStart = 0;
            for (int i = 0; i < maxLines; ++i) {
                QTextLine line = layout.createLine();
                if (!line.isValid()) {
                    layout.endLayout();
                    return std::nullopt;
                }
                line.setLineWidth(maxWidth);
                lastLineStart = line.textStart();
            }
            const bool overflows = layout.createLine().isValid();
            layout.endLayout();
            return overflows ? std::optional<qsizetype>(lastLineStart) : std::nullopt;
        }

        [[nodiscard]] QString elideLineWithExtension(const QString& text, qsizetype extStart, const QFontMetricsF& fm, const QFont& font, qreal maxWidth) {
            const QString kEllipsis = QStringLiteral("\u2026");
            const auto    fitsOne   = [&](const QString& s) { return !overflowLastLineStart(s, font, maxWidth, 1).has_value(); };
            if (extStart < 0 || extStart >= text.size()) {
                QString elided = fm.elidedText(text, Qt::ElideRight, maxWidth);
                if (!fitsOne(elided))
                    elided = fm.elidedText(text, Qt::ElideRight, std::max<qreal>(0.0, maxWidth - 1.0));
                return elided;
            }

            const QString stem          = text.left(extStart);
            const QString ext           = text.sliced(extStart);
            const qreal   extWidth      = fm.horizontalAdvance(ext);
            const qreal   ellipsisWidth = fm.horizontalAdvance(kEllipsis);
            if (extWidth + ellipsisWidth > maxWidth)
                return fm.elidedText(text, Qt::ElideRight, maxWidth);

            qreal budget = maxWidth - extWidth;
            for (int attempt = 0; attempt < 6; ++attempt) {
                QString elidedStem = fm.elidedText(stem, Qt::ElideRight, budget);
                if (elidedStem == stem && !stem.isEmpty()) {
                    budget     = std::max<qreal>(ellipsisWidth, fm.horizontalAdvance(stem) - 1.0);
                    elidedStem = fm.elidedText(stem, Qt::ElideRight, budget);
                    if (elidedStem == stem)
                        elidedStem = kEllipsis;
                }
                if (elidedStem.isEmpty())
                    elidedStem = kEllipsis;
                QString candidate = elidedStem + ext;
                if (fitsOne(candidate))
                    return candidate;
                const qreal overflow = std::max<qreal>(1.0, fm.horizontalAdvance(candidate) - maxWidth);
                budget               = std::min(budget - overflow, fm.horizontalAdvance(elidedStem) - 0.5);
                if (budget < ellipsisWidth)
                    break;
            }

            const QString minimal = kEllipsis + ext;
            if (fitsOne(minimal))
                return minimal;
            return fm.elidedText(text, Qt::ElideRight, maxWidth);
        }

    } // namespace

    CLoafFormat::CLoafFormat(QObject* parent) : QObject(parent) {}

    CLoafFormat* CLoafFormat::instance() {
        static QPointer<CLoafFormat> inst;
        if (!inst)
            inst = new CLoafFormat(QCoreApplication::instance());
        return inst;
    }

    CLoafFormat* CLoafFormat::create(QQmlEngine* qmlEngine, QJSEngine* jsEngine) {
        Q_UNUSED(qmlEngine);
        Q_UNUSED(jsEngine);
        CLoafFormat* inst = instance();
        QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
        return inst;
    }

    QString CLoafFormat::formatBytes(double bytes) const {
        const double     b   = std::isfinite(bytes) && bytes > 0.0 ? bytes : 0.0;
        constexpr double kMb = 1024.0 * 1024.0;
        constexpr double kGb = 1024.0 * kMb;
        constexpr double kTb = 1024.0 * kGb;
        if (b >= kTb)
            return QString::number(b / kTb, 'f', 1) + QStringLiteral(" TB");
        if (b >= kGb)
            return QString::number(b / kGb, 'f', 1) + QStringLiteral(" GB");
        if (b >= kMb)
            return QString::number(b / kMb, 'f', 1) + QStringLiteral(" MB");
        if (b > 0.0)
            return QString::number(b / 1024.0, 'f', 0) + QStringLiteral(" KB");
        return QStringLiteral("0 B");
    }

    QString CLoafFormat::number(double value) const {
        return QLocale().toString(value, 'f', 0);
    }

    QString CLoafFormat::plural(int count, const QString& one, const QString& many) const {
        return count == 1 ? one : many.arg(number(static_cast<double>(count)));
    }

    QString CLoafFormat::relativeTime(qint64 timestampSeconds) const {
        if (timestampSeconds <= 0)
            return QStringLiteral("-");
        const qint64 now     = QDateTime::currentSecsSinceEpoch();
        const qint64 elapsed = std::max<qint64>(0, now - timestampSeconds);
        if (elapsed < 60)
            return QCoreApplication::translate("Theme", "Just now");
        if (elapsed < 3600)
            return QCoreApplication::translate("Theme", "%1m ago").arg(number(static_cast<double>(elapsed / 60)));
        if (elapsed < 86400)
            return QCoreApplication::translate("Theme", "%1h ago").arg(number(static_cast<double>(elapsed / 3600)));
        if (elapsed < 86400 * 7)
            return QCoreApplication::translate("Theme", "%1d ago").arg(number(static_cast<double>(elapsed / 86400)));
        return QLocale().toString(QDateTime::fromSecsSinceEpoch(timestampSeconds).date(), QLocale::ShortFormat);
    }

    QString CLoafFormat::absoluteTime(qint64 timestampSeconds) const {
        if (timestampSeconds <= 0)
            return QStringLiteral("-");
        const QLocale   loc;
        const QDateTime dt = QDateTime::fromSecsSinceEpoch(timestampSeconds);
        return loc.toString(dt.date(), QLocale::ShortFormat) + QStringLiteral("  ") + loc.toString(dt.time(), QLocale::ShortFormat);
    }

    QString CLoafFormat::categoryName(const QString& key) const {
        if (key == QLatin1StringView("folder"))
            return QCoreApplication::translate("Theme", "Folder");
        if (key == QLatin1StringView("image"))
            return QCoreApplication::translate("Theme", "Image");
        if (key == QLatin1StringView("video"))
            return QCoreApplication::translate("Theme", "Video");
        if (key == QLatin1StringView("audio"))
            return QCoreApplication::translate("Theme", "Audio");
        if (key == QLatin1StringView("code"))
            return QCoreApplication::translate("Theme", "Code");
        if (key == QLatin1StringView("archive"))
            return QCoreApplication::translate("Theme", "Archive");
        if (key == QLatin1StringView("document"))
            return QCoreApplication::translate("Theme", "Document");
        if (key == QLatin1StringView("text"))
            return QCoreApplication::translate("Theme", "Text");
        if (key == QLatin1StringView("font"))
            return QCoreApplication::translate("Theme", "Font");
        if (key == QLatin1StringView("application"))
            return QCoreApplication::translate("Theme", "Application");
        if (key == QLatin1StringView("file"))
            return QCoreApplication::translate("Theme", "File");
        return key;
    }

    QString CLoafFormat::substitute(const QString& tmpl, const QVariantList& values) const {
        const QStringView view(tmpl);
        QString           out;
        out.reserve(view.size());
        qsizetype last = 0;
        qsizetype pos  = 0;
        while (pos < view.size()) {
            const qsizetype pct = view.indexOf(QLatin1Char('%'), pos);
            if (pct < 0)
                break;
            qsizetype digitEnd = pct + 1;
            while (digitEnd < view.size() && view.at(digitEnd) >= QLatin1Char('0') && view.at(digitEnd) <= QLatin1Char('9'))
                ++digitEnd;
            if (digitEnd == pct + 1) {
                pos = pct + 1;
                continue;
            }
            out += view.sliced(last, pct - last);
            bool      overflow = false;
            long long parsed   = 0;
            for (qsizetype d = pct + 1; d < digitEnd; ++d) {
                parsed = parsed * 10 + (view.at(d).unicode() - '0');
                if (parsed > std::numeric_limits<int>::max()) {
                    overflow = true;
                    break;
                }
            }
            const qsizetype idx = overflow ? -1 : static_cast<qsizetype>(parsed) - 1;
            if (idx >= 0 && idx < values.size() && !values.at(idx).isNull())
                out += values.at(idx).toString();
            else
                out += view.sliced(pct, digitEnd - pct);
            last = digitEnd;
            pos  = digitEnd;
        }
        out += view.sliced(last);
        return out;
    }

    QString CLoafFormat::formatQuickLookHtml(const QString& text, const QString& kind, const QString& language, bool lowPower, const QVariantMap& colors) const {
        return CQuickLookFormatter::formatHtml(text, kind, language, lowPower, colors);
    }

    QVariantMap CLoafFormat::formatQuickLook(const QString& text, const QString& kind, const QString& language, bool lowPower, const QVariantMap& colors) const {
        auto formatted = CQuickLookFormatter::format(text, kind, language, lowPower, colors);
        return {
            {QStringLiteral("html"), std::move(formatted.html)},
            {QStringLiteral("properties"), std::move(formatted.properties)},
        };
    }

    QString CLoafFormat::formatCountWithSize(const QString& countText, const QString& sizeText, const QString& sizeState) const {
        if (sizeState == QLatin1StringView("calculating"))
            return countText + QStringLiteral(" · ") + QCoreApplication::translate("FilePane", "…");
        if (sizeState == QLatin1StringView("ready") && !sizeText.isEmpty())
            return countText + QStringLiteral(" · ") + sizeText;
        if (sizeState == QLatin1StringView("used") && !sizeText.isEmpty())
            return countText + QStringLiteral(" · ") + QCoreApplication::translate("FilePane", "%1 used").arg(sizeText);
        if (sizeState == QLatin1StringView("partial") && !sizeText.isEmpty())
            return countText + QStringLiteral(" · ") + QCoreApplication::translate("FilePane", "%1 (partial)").arg(sizeText);
        if (sizeState == QLatin1StringView("unavailable"))
            return countText + QStringLiteral(" · ") + QCoreApplication::translate("FilePane", "unavailable");
        return countText;
    }

    QString CLoafFormat::elideFileName(const QString& name, const QFont& font, qreal maxWidth, int maxLines, bool isDir) const {
        if (name.isEmpty() || maxWidth <= 0.0)
            return name;

        const int           lines = std::max(1, maxLines);
        const QFontMetricsF fm(font);
        const qreal         advance = fm.horizontalAdvance(name);
        if (advance <= maxWidth - 4.0)
            return name;

        const std::optional<qsizetype> lastStart = overflowLastLineStart(name, font, maxWidth, lines);
        if (!lastStart.has_value())
            return name;

        const qsizetype extStart = extensionStartIndex(name, isDir);
        if (lines == 1)
            return elideLineWithExtension(name, extStart, fm, font, maxWidth);

        const QString   prefix    = name.left(*lastStart);
        const QString   remainder = name.sliced(*lastStart);
        const qsizetype remExt    = (extStart >= *lastStart) ? (extStart - *lastStart) : -1;
        return prefix + QLatin1Char('\n') + elideLineWithExtension(remainder, remExt, fm, font, maxWidth);
    }

} // namespace loaf
