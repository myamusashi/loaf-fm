#include "LoafFormat.hpp"

#include "quicklook/QuickLookFormatter.hpp"

#include "qcoreapplication.h"
#include "qdatetime.h"
#include "qjsengine.h"
#include "qlocale.h"
#include "qpointer.h"
#include "qqmlengine.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace loaf {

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

} // namespace loaf
