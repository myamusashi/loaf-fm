#include "DbusUtil.hpp"

#include "qcoreapplication.h"
#include "qdbusargument.h"
#include "qdbuspendingcall.h"
#include "qmetaobject.h"
#include "qthread.h"

#include <utility>

namespace loaf {

    std::string stripNulBytes(QByteArray bytes) {
        while (bytes.endsWith('\0'))
            bytes.chop(1);
        return bytes.toStdString();
    }

    std::string demarshalBytePath(const QVariant& value) {
        if (!value.isValid())
            return {};
        if (value.userType() == qMetaTypeId<QDBusArgument>()) {
            QByteArray bytes;
            value.value<QDBusArgument>() >> bytes;
            return stripNulBytes(std::move(bytes));
        }
        return stripNulBytes(value.toByteArray());
    }

    std::vector<std::string> demarshalBytePathList(const QVariant& value) {
        std::vector<std::string> out;
        if (!value.isValid())
            return out;
        if (value.userType() == qMetaTypeId<QDBusArgument>()) {
            const QDBusArgument arg = value.value<QDBusArgument>();
            arg.beginArray();
            while (!arg.atEnd()) {
                QByteArray bytes;
                arg >> bytes;
                std::string path = stripNulBytes(std::move(bytes));
                if (!path.empty())
                    out.push_back(std::move(path));
            }
            arg.endArray();
            return out;
        }
        for (const QByteArray& bytes : value.value<QList<QByteArray>>()) {
            std::string path = stripNulBytes(bytes);
            if (!path.empty())
                out.push_back(std::move(path));
        }
        return out;
    }

    QString demarshalObjectPath(const QVariant& value) {
        if (!value.isValid())
            return {};
        if (value.userType() == qMetaTypeId<QDBusArgument>()) {
            QDBusObjectPath path;
            value.value<QDBusArgument>() >> path;
            return path.path();
        }
        if (value.canConvert<QDBusObjectPath>())
            return value.value<QDBusObjectPath>().path();
        return value.toString();
    }

    QList<QDBusObjectPath> demarshalObjectPathList(const QVariant& value) {
        QList<QDBusObjectPath> out;
        if (!value.isValid())
            return out;
        if (value.userType() == qMetaTypeId<QDBusArgument>()) {
            const QDBusArgument arg = value.value<QDBusArgument>();
            arg.beginArray();
            while (!arg.atEnd()) {
                QDBusObjectPath path;
                arg >> path;
                out.append(path);
            }
            arg.endArray();
            return out;
        }
        return value.value<QList<QDBusObjectPath>>();
    }

    QVariant unwrapDbusVariant(QVariant value) {
        while (value.canConvert<QDBusVariant>())
            value = value.value<QDBusVariant>().variant();
        return value;
    }

    QVariant readDbusProperty(const QDBusConnection& bus, const QString& service, const QString& path, const QString& interface, const QString& property, int timeoutMs) {
        if (!bus.isConnected())
            return {};
        QDBusMessage msg = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        msg << interface << property;
        const QDBusMessage reply = bus.call(msg, QDBus::Block, timeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return {};
        return unwrapDbusVariant(reply.arguments().constFirst());
    }

    void asyncDbusCall(QDBusConnection bus, QDBusMessage msg, int timeoutMs, std::move_only_function<void(const QDBusMessage&)> onReply) {
        QCoreApplication* app = QCoreApplication::instance();
        if (app == nullptr) {
            if (onReply)
                onReply(QDBusMessage::createError(QDBusError::Failed, QStringLiteral("No QCoreApplication")));
            return;
        }
        auto invoke = [bus = std::move(bus), msg = std::move(msg), timeoutMs, onReply = std::move(onReply), app]() mutable {
            if (!bus.isConnected()) {
                if (onReply)
                    onReply(QDBusMessage::createError(QDBusError::NoServer, QStringLiteral("D-Bus unavailable")));
                return;
            }
            const QDBusPendingCall pending = bus.asyncCall(msg, timeoutMs);
            auto*                  watcher = new QDBusPendingCallWatcher(pending, app);
            QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [onReply = std::move(onReply)](QDBusPendingCallWatcher* self) mutable {
                const QDBusMessage reply = self->reply();
                self->deleteLater();
                if (onReply)
                    onReply(reply);
            });
        };
        if (QThread::currentThread() == app->thread())
            invoke();
        else
            QMetaObject::invokeMethod(app, std::move(invoke), Qt::QueuedConnection);
    }

    QVariant readPortalSetting(const QString& ns, const QString& key, int timeoutMs) {
        const QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return {};
        QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                           QStringLiteral("org.freedesktop.portal.Settings"), QStringLiteral("Read"));
        call << ns << key;
        const QDBusMessage reply = bus.call(call, QDBus::Block, timeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return {};
        return unwrapDbusVariant(reply.arguments().constFirst());
    }

    void asyncReadPortalSetting(QObject* parent, const QString& ns, const QString& key, std::move_only_function<void(QVariant)> onValue, int timeoutMs) {
        const QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            if (onValue)
                onValue({});
            return;
        }
        QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                           QStringLiteral("org.freedesktop.portal.Settings"), QStringLiteral("Read"));
        call << ns << key;
        const QDBusPendingCall pending = bus.asyncCall(call, timeoutMs);
        auto*                  watcher = new QDBusPendingCallWatcher(pending, parent);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [onValue = std::move(onValue)](QDBusPendingCallWatcher* self) mutable {
            const QDBusMessage reply = self->reply();
            self->deleteLater();
            if (!onValue)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                onValue({});
                return;
            }
            onValue(unwrapDbusVariant(reply.arguments().constFirst()));
        });
    }

} // namespace loaf
