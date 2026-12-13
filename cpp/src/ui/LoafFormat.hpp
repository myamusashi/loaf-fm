#pragma once

#include "qfont.h"
#include "qobject.h"
#include "qstring.h"
#include "qvariant.h"

class QJSEngine;
class QQmlEngine;

namespace loaf {

    // Ownership: C++-owned singleton exposed to QML as LoafFormat.
    class CLoafFormat : public QObject {
        Q_OBJECT

      public:
        static CLoafFormat*               instance();
        static CLoafFormat*               create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);

        [[nodiscard]] Q_INVOKABLE QString formatBytes(double bytes) const;
        [[nodiscard]] Q_INVOKABLE QString number(double value) const;
        [[nodiscard]] Q_INVOKABLE QString plural(int count, const QString& one, const QString& many) const;
        [[nodiscard]] Q_INVOKABLE QString relativeTime(qint64 timestampSeconds) const;
        [[nodiscard]] Q_INVOKABLE QString absoluteTime(qint64 timestampSeconds) const;
        [[nodiscard]] Q_INVOKABLE QString categoryName(const QString& key) const;
        [[nodiscard]] Q_INVOKABLE QString substitute(const QString& tmpl, const QVariantList& values) const;
        [[nodiscard]] Q_INVOKABLE QString formatQuickLookHtml(const QString& text, const QString& kind, const QString& language, bool lowPower, const QVariantMap& colors) const;
        [[nodiscard]] Q_INVOKABLE QVariantMap formatQuickLook(const QString& text, const QString& kind, const QString& language, bool lowPower, const QVariantMap& colors) const;
        [[nodiscard]] Q_INVOKABLE QString     formatCountWithSize(const QString& countText, const QString& sizeText, const QString& sizeState) const;
        [[nodiscard]] Q_INVOKABLE QString     elideFileName(const QString& name, const QFont& font, qreal maxWidth, int maxLines = 1, bool isDir = false) const;

      private:
        explicit CLoafFormat(QObject* parent = nullptr);
    };

} // namespace loaf
