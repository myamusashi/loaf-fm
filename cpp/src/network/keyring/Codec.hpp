#pragma once

#include "qbytearray.h"
#include "qdbusargument.h"
#include "qdbusextratypes.h"
#include "qdbusmessage.h"
#include "qlist.h"
#include "qmap.h"
#include "qstring.h"

#include <optional>
#include <string>

namespace loaf {

    struct SNetworkProfile;

    struct SSecretPayload {
        QDBusObjectPath session;
        QByteArray      parameters;
        QByteArray      value;
        QString         contentType;
    };

    QDBusArgument&       operator<<(QDBusArgument& argument, const SSecretPayload& secret);
    const QDBusArgument& operator>>(const QDBusArgument& argument, SSecretPayload& secret);

    namespace keyring {

        using TSecretAttributes = QMap<QString, QString>;
        using TObjectPathList   = QList<QDBusObjectPath>;
        using TSecretMap        = QMap<QDBusObjectPath, SSecretPayload>;

        [[nodiscard]] QString                    secretService();
        [[nodiscard]] QString                    secretServicePath();
        [[nodiscard]] QString                    defaultCollectionPath();

        void                                     registerSecretMetaTypes();
        [[nodiscard]] TSecretAttributes          buildAttributeMap(const SNetworkProfile& profile);
        [[nodiscard]] std::optional<std::string> extractFirstSecret(const QDBusMessage& reply);
        void                                     closeSessionNoBlock(const QString& sessionPath);

        class CScopedSecretSession {
          public:
            explicit CScopedSecretSession(QString path) : mPath(std::move(path)) {}
            ~CScopedSecretSession() {
                closeSessionNoBlock(mPath);
            }
            CScopedSecretSession(const CScopedSecretSession&)                   = delete;
            CScopedSecretSession&        operator=(const CScopedSecretSession&) = delete;

            [[nodiscard]] const QString& path() const {
                return mPath;
            }

          private:
            QString mPath;
        };

        [[nodiscard]] QDBusMessage makeOpenSessionMsg();
        [[nodiscard]] QDBusMessage makeSearchItemsMsg(const TSecretAttributes& attrs);
        [[nodiscard]] QDBusMessage makeUnlockMsg(const TObjectPathList& objects);
        [[nodiscard]] QDBusMessage makeGetSecretsMsg(const TObjectPathList& items, const QString& sessionPath);
        [[nodiscard]] QDBusMessage makeCreateItemMsg(const SNetworkProfile& profile, const TSecretAttributes& attrs, const QString& sessionPath, const QByteArray& passwordBytes);

    } // namespace keyring

} // namespace loaf

Q_DECLARE_METATYPE(loaf::SSecretPayload)
