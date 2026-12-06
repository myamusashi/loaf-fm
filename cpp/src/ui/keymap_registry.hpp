#pragma once

#include "qhash.h"
#include "qobject.h"
#include "qstring.h"
#include "qvariant.h"

class QJSEngine;
class QQmlEngine;

namespace loaf {

    // Ownership: C++-owned singleton exposed to QML as KeymapRegistry.
    class CKeymapRegistry : public QObject {
        Q_OBJECT
        Q_PROPERTY(int revision READ revision NOTIFY changed)

      public:
        static CKeymapRegistry* instance();
        static CKeymapRegistry* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);

        [[nodiscard]] int       revision() const {
            return mRevision;
        }

        [[nodiscard]] Q_INVOKABLE QString     defaultShortcut(const QString& action) const;
        [[nodiscard]] Q_INVOKABLE QString     shortcutFor(const QString& action) const;
        Q_INVOKABLE void                      setShortcut(const QString& action, const QString& seq);
        Q_INVOKABLE void                      resetShortcut(const QString& action);
        Q_INVOKABLE void                      resetAll();
        [[nodiscard]] Q_INVOKABLE QString     findConflict(const QString& action, const QString& seq) const;
        [[nodiscard]] Q_INVOKABLE QString     keyEventToSequence(int key, int modifiers, const QString& text) const;
        [[nodiscard]] Q_INVOKABLE QVariantMap bindingsMap() const;
        [[nodiscard]] Q_INVOKABLE QVariantMap defaultsMap() const;
        Q_INVOKABLE void                      reload();

      Q_SIGNALS:
        void changed();

      private:
        explicit CKeymapRegistry(QObject* parent = nullptr);
        void                    loadFromStore();
        void                    saveToStore() const;

        QHash<QString, QString> mOverrides;
        int                     mRevision = 0;
    };

} // namespace loaf
