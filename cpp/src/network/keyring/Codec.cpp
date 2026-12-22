#include "Codec.hpp"

#include "../Service.hpp"
#include "Service.hpp"

#include "qdbusconnection.h"
#include "qdbusmetatype.h"
#include "qvariant.h"

#include <mutex>

namespace loaf {

    QDBusArgument& operator<<(QDBusArgument& argument, const SSecretPayload& secret) {
        argument.beginStructure();
        argument << secret.session << secret.parameters << secret.value << secret.contentType;
        argument.endStructure();
        return argument;
    }

    const QDBusArgument& operator>>(const QDBusArgument& argument, SSecretPayload& secret) {
        argument.beginStructure();
        argument >> secret.session >> secret.parameters >> secret.value >> secret.contentType;
        argument.endStructure();
        return argument;
    }

    namespace keyring {

        QString secretService() {
            return QStringLiteral("org.freedesktop.secrets");
        }

        QString secretServicePath() {
            return QStringLiteral("/org/freedesktop/secrets");
        }

        QString defaultCollectionPath() {
            return QStringLiteral("/org/freedesktop/secrets/aliases/default");
        }

        void registerSecretMetaTypes() {
            static std::once_flag once;
            std::call_once(once, []() {
                qDBusRegisterMetaType<TSecretAttributes>();
                qDBusRegisterMetaType<TObjectPathList>();
                qDBusRegisterMetaType<SSecretPayload>();
                qDBusRegisterMetaType<TSecretMap>();
            });
        }

        TSecretAttributes buildAttributeMap(const SNetworkProfile& profile) {
            const auto        pairs = CNetworkKeyring::keyringAttributes(profile);
            TSecretAttributes map;
            for (std::size_t i = 0; i + 1 < pairs.size(); i += 2)
                map.insert(QString::fromStdString(pairs[i]), QString::fromStdString(pairs[i + 1]));
            return map;
        }

        std::optional<std::string> extractFirstSecret(const QDBusMessage& reply) {
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
                return std::nullopt;
            const QVariant first = reply.arguments().constFirst();
            if (first.userType() != qMetaTypeId<QDBusArgument>())
                return std::nullopt;
            const QDBusArgument arg = first.value<QDBusArgument>();
            std::string         password;
            arg.beginMap();
            while (!arg.atEnd()) {
                arg.beginMapEntry();
                QDBusObjectPath itemPath;
                SSecretPayload  payload;
                arg >> itemPath >> payload;
                arg.endMapEntry();
                if (password.empty() && !payload.value.isEmpty())
                    password = payload.value.toStdString();
            }
            arg.endMap();
            while (!password.empty() && (password.back() == '\n' || password.back() == '\r'))
                password.pop_back();
            if (password.empty())
                return std::nullopt;
            return password;
        }

        void closeSessionNoBlock(const QString& sessionPath) {
            if (sessionPath.isEmpty() || sessionPath == QLatin1StringView("/"))
                return;
            QDBusConnection bus = QDBusConnection::sessionBus();
            if (!bus.isConnected())
                return;
            const QDBusMessage msg = QDBusMessage::createMethodCall(secretService(), sessionPath, QStringLiteral("org.freedesktop.Secret.Session"), QStringLiteral("Close"));
            (void)bus.send(msg);
        }

        QDBusMessage makeOpenSessionMsg() {
            QDBusMessage msg =
                QDBusMessage::createMethodCall(secretService(), secretServicePath(), QStringLiteral("org.freedesktop.Secret.Service"), QStringLiteral("OpenSession"));
            msg << QStringLiteral("plain") << QVariant::fromValue(QDBusVariant(QString{}));
            return msg;
        }

        QDBusMessage makeSearchItemsMsg(const TSecretAttributes& attrs) {
            QDBusMessage msg =
                QDBusMessage::createMethodCall(secretService(), secretServicePath(), QStringLiteral("org.freedesktop.Secret.Service"), QStringLiteral("SearchItems"));
            msg << QVariant::fromValue(attrs);
            return msg;
        }

        QDBusMessage makeUnlockMsg(const TObjectPathList& objects) {
            QDBusMessage msg = QDBusMessage::createMethodCall(secretService(), secretServicePath(), QStringLiteral("org.freedesktop.Secret.Service"), QStringLiteral("Unlock"));
            msg << QVariant::fromValue(objects);
            return msg;
        }

        QDBusMessage makeGetSecretsMsg(const TObjectPathList& items, const QString& sessionPath) {
            QDBusMessage msg = QDBusMessage::createMethodCall(secretService(), secretServicePath(), QStringLiteral("org.freedesktop.Secret.Service"), QStringLiteral("GetSecrets"));
            msg << QVariant::fromValue(items) << QVariant::fromValue(QDBusObjectPath(sessionPath));
            return msg;
        }

        QDBusMessage makeCreateItemMsg(const SNetworkProfile& profile, const TSecretAttributes& attrs, const QString& sessionPath, const QByteArray& passwordBytes) {
            QVariantMap props;
            props.insert(QStringLiteral("org.freedesktop.Secret.Item.Label"), QStringLiteral("Loaf network password (%1)").arg(QString::fromStdString(profile.label())));
            props.insert(QStringLiteral("org.freedesktop.Secret.Item.Attributes"), QVariant::fromValue(attrs));

            SSecretPayload secret;
            secret.session     = QDBusObjectPath(sessionPath);
            secret.value       = passwordBytes;
            secret.contentType = QStringLiteral("text/plain");

            QDBusMessage msg =
                QDBusMessage::createMethodCall(secretService(), defaultCollectionPath(), QStringLiteral("org.freedesktop.Secret.Collection"), QStringLiteral("CreateItem"));
            msg << props << QVariant::fromValue(secret) << true;
            return msg;
        }

    } // namespace keyring

} // namespace loaf
