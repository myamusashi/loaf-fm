#pragma once

#include "qdbusargument.h"
#include "qjsonobject.h"
#include "qlist.h"
#include "qmetatype.h"
#include "qstring.h"
#include "qvariant.h"

namespace loaf {

    // D-Bus wire types for org.freedesktop.impl.portal.FileChooser.
    struct SPortalPattern {
        uint    kind = 0;
        QString pattern;
    };

    struct SPortalFilter {
        QString               name;
        QList<SPortalPattern> patterns;
    };

    struct SPortalChoicePair {
        QString id;
        QString label;
    };

    struct SPortalChoice {
        QString                  id;
        QString                  label;
        QList<SPortalChoicePair> values;
        QString                  selected;
    };

    QDBusArgument&       operator<<(QDBusArgument& argument, const SPortalPattern& pattern);
    const QDBusArgument& operator>>(const QDBusArgument& argument, SPortalPattern& pattern);
    QDBusArgument&       operator<<(QDBusArgument& argument, const SPortalFilter& filter);
    const QDBusArgument& operator>>(const QDBusArgument& argument, SPortalFilter& filter);
    QDBusArgument&       operator<<(QDBusArgument& argument, const SPortalChoicePair& pair);
    const QDBusArgument& operator>>(const QDBusArgument& argument, SPortalChoicePair& pair);
    QDBusArgument&       operator<<(QDBusArgument& argument, const SPortalChoice& choice);
    const QDBusArgument& operator>>(const QDBusArgument& argument, SPortalChoice& choice);

    class CPortalDbusCodec {
      public:
        static void                      registerMetaTypes();
        [[nodiscard]] static QJsonObject buildRequestObject(const QString& kind, const QString& handle, const QString& appId, const QString& parentWindow, const QString& title,
                                                            const QVariantMap& options);
        [[nodiscard]] static QString     buildRequestJson(const QString& kind, const QString& handle, const QString& appId, const QString& parentWindow, const QString& title,
                                                          const QVariantMap& options);
        [[nodiscard]] static QVariantMap resultsFromJson(const QString& json);
    };

} // namespace loaf

Q_DECLARE_METATYPE(loaf::SPortalPattern)
Q_DECLARE_METATYPE(QList<loaf::SPortalPattern>)
Q_DECLARE_METATYPE(loaf::SPortalFilter)
Q_DECLARE_METATYPE(QList<loaf::SPortalFilter>)
Q_DECLARE_METATYPE(loaf::SPortalChoicePair)
Q_DECLARE_METATYPE(QList<loaf::SPortalChoicePair>)
Q_DECLARE_METATYPE(loaf::SPortalChoice)
Q_DECLARE_METATYPE(QList<loaf::SPortalChoice>)
