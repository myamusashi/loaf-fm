#pragma once

#include "qobject.h"
#include "qstring.h"
#include "qstringlist.h"
#include "qvariant.h"

namespace loaf {

    // Context-menu visibility filtering (full/minimal/custom) and saved action-order sorting.
    // Ownership: QML-parented when instantiated in QML, or C++-parented in tests.
    class CContextMenuController : public QObject {
        Q_OBJECT

      public:
        explicit CContextMenuController(QObject* parent = nullptr);

        [[nodiscard]] Q_INVOKABLE bool shouldIncludeAction(const QString& itemKey, const QString& mode, const QVariantMap& disabledItems) const;
        [[nodiscard]] Q_INVOKABLE QList<int>   filterAndOrderIndices(const QStringList& itemKeys, const QString& mode, const QVariantMap& disabledItems) const;
        [[nodiscard]] Q_INVOKABLE QVariantList orderActions(const QVariantList& baseActions) const;
        [[nodiscard]] Q_INVOKABLE QStringList  savedActionOrder() const;
        Q_INVOKABLE void                       saveActionOrder(const QStringList& orderIds) const;
        Q_INVOKABLE void                       resetActionOrder() const;
    };

} // namespace loaf
