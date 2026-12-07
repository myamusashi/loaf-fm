#pragma once

#include "qobject.h"
#include "qstring.h"
#include "qstringlist.h"
#include "qvariant.h"

namespace loaf {

    // Per-directory and universal view-preference resolution, inheritance climbing, and persistence.
    // Ownership: QML-parented when instantiated in main.qml, or C++-parented in tests.
    class CViewPrefsController : public QObject {
        Q_OBJECT

        Q_PROPERTY(QString mode READ mode NOTIFY modeChanged)
        Q_PROPERTY(QVariantMap universal READ universal NOTIFY prefsChanged)
        Q_PROPERTY(QVariantMap dirs READ dirs NOTIFY prefsChanged)

      public:
        explicit CViewPrefsController(QObject* parent = nullptr);

        [[nodiscard]] QString mode() const {
            return mMode;
        }
        [[nodiscard]] QVariantMap universal() const {
            return mUniversal;
        }
        [[nodiscard]] QVariantMap dirs() const {
            return mDirs;
        }

        Q_INVOKABLE void                      load(const QVariantMap& fallbackUniversal);
        [[nodiscard]] Q_INVOKABLE QVariantMap scopeFor(const QString& path, const QString& locationKind) const;
        Q_INVOKABLE void                      refreshMode(const QString& path, const QString& locationKind);
        Q_INVOKABLE void setPreference(const QString& locationKind, const QString& path, const QVariantMap& liveSnapshot, const QString& key, const QVariant& value);
        Q_INVOKABLE void setMode(const QString& locationKind, const QString& path, const QVariantMap& liveSnapshot, const QString& mode);

      Q_SIGNALS:
        void modeChanged();
        void prefsChanged();

      private:
        static constexpr int         kMaxDirs = 500;

        [[nodiscard]] static QString parentPath(const QString& path);
        [[nodiscard]] QVariantMap    resolveEntry(const QString& path) const;
        void                         saveUniversal() const;
        void                         saveDirs();

        QVariantMap                  mUniversal;
        QVariantMap                  mDirs;
        QStringList                  mDirOrder;
        QString                      mMode   = QStringLiteral("parent");
        bool                         mLoaded = false;
    };

} // namespace loaf
