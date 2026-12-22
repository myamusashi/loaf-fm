#pragma once

#include "qbytearray.h"
#include "qdbusconnection.h"
#include "qdbusextratypes.h"
#include "qdbusmessage.h"
#include "qlist.h"
#include "qobject.h"
#include "qstring.h"
#include "qvariant.h"

#include <functional>
#include <string>
#include <vector>

namespace loaf {

    [[nodiscard]] std::string              stripNulBytes(QByteArray bytes);
    [[nodiscard]] std::string              demarshalBytePath(const QVariant& value);
    [[nodiscard]] std::vector<std::string> demarshalBytePathList(const QVariant& value);
    [[nodiscard]] QString                  demarshalObjectPath(const QVariant& value);
    [[nodiscard]] QList<QDBusObjectPath>   demarshalObjectPathList(const QVariant& value);
    [[nodiscard]] QVariant                 unwrapDbusVariant(QVariant value);

    [[nodiscard]] QVariant readDbusProperty(const QDBusConnection& bus, const QString& service, const QString& path, const QString& interface, const QString& property,
                                            int timeoutMs = 1500);

    void                   asyncDbusCall(QDBusConnection bus, QDBusMessage msg, int timeoutMs, std::move_only_function<void(const QDBusMessage&)> onReply);

    [[nodiscard]] QVariant readPortalSetting(const QString& ns, const QString& key, int timeoutMs = 500);
    void                   asyncReadPortalSetting(QObject* parent, const QString& ns, const QString& key, std::move_only_function<void(QVariant)> onValue, int timeoutMs = 500);

} // namespace loaf
