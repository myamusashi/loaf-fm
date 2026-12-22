#include "NetworkKeyring.hpp"

#include "../core/Util.hpp"
#include "NetworkService.hpp"

#include "qbytearray.h"
#include "qcoreapplication.h"
#include "qdbusargument.h"
#include "qdbusconnection.h"
#include "qdbusmessage.h"
#include "qdbusmetatype.h"
#include "qdbuspendingcall.h"
#include "qlist.h"
#include "qmap.h"
#include "qmetaobject.h"
#include "qpointer.h"
#include "qthread.h"
#include "qtimer.h"
#include "qvariant.h"

#include <memory>
#include <mutex>

namespace loaf {

    struct SSecretPayload {
        QDBusObjectPath session;
        QByteArray      parameters;
        QByteArray      value;
        QString         contentType;
    };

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

} // namespace loaf

Q_DECLARE_METATYPE(loaf::SSecretPayload)

namespace loaf {
    namespace {

        using TSecretAttributes = QMap<QString, QString>;
        using TObjectPathList   = QList<QDBusObjectPath>;
        using TSecretMap        = QMap<QDBusObjectPath, SSecretPayload>;

        constexpr int kSecretTimeoutMs = 4000;
        constexpr int kPromptTimeoutMs = 60000;

        QString       secretService() {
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

        TObjectPathList demarshalObjectPathList(const QVariant& value) {
            TObjectPathList out;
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
            return value.value<TObjectPathList>();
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

        struct SAsyncSecretState {
            QString                                                   sessionPath;
            QPointer<QTimer>                                          timer;
            QPointer<CSecretPromptWatcher>                            promptWatcher;
            bool                                                      finished = false;
            std::move_only_function<void(std::optional<std::string>)> onLookup;
            std::move_only_function<void(bool)>                       onStore;

            void                                                      completeLookup(std::optional<std::string> pw) {
                if (finished)
                    return;
                finished = true;
                cleanup();
                if (onLookup)
                    onLookup(std::move(pw));
            }

            void completeStore(bool ok) {
                if (finished)
                    return;
                finished = true;
                cleanup();
                if (onStore)
                    onStore(ok);
            }

            void cleanup() {
                if (timer) {
                    timer->stop();
                    timer->deleteLater();
                }
                if (promptWatcher) {
                    promptWatcher->cancel();
                    promptWatcher->deleteLater();
                }
                closeSessionNoBlock(sessionPath);
                sessionPath.clear();
            }
        };

        void runOnMainThread(std::move_only_function<void()> fn) {
            QCoreApplication* app = QCoreApplication::instance();
            if (app == nullptr) {
                fn();
                return;
            }
            if (QThread::currentThread() != app->thread()) {
                QPointer<QCoreApplication> guard(app);
                QMetaObject::invokeMethod(
                    app,
                    [guard, fn = std::move(fn)]() mutable {
                        if (guard)
                            fn();
                    },
                    Qt::QueuedConnection);
                return;
            }
            fn();
        }

        void asyncSessionCall(const QDBusMessage& msg, int timeoutMs, std::move_only_function<void(const QDBusMessage&)> onReply) {
            QCoreApplication* app = QCoreApplication::instance();
            QDBusConnection   bus = QDBusConnection::sessionBus();
            if (app == nullptr || !bus.isConnected()) {
                if (onReply)
                    onReply(QDBusMessage::createError(QStringLiteral("org.freedesktop.DBus.Error.Disconnected"), QString{}));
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
        }

    } // namespace

    CSecretPromptWatcher::CSecretPromptWatcher(QObject* parent) : QObject(parent) {}

    CSecretPromptWatcher::~CSecretPromptWatcher() {
        cancel();
    }

    bool CSecretPromptWatcher::start(const QString& promptPath, TCompletedFn onCompleted) {
        cancel();
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected() || promptPath.isEmpty() || promptPath == QLatin1StringView("/"))
            return false;

        mPromptPath  = promptPath;
        mOnCompleted = std::move(onCompleted);
        if (!bus.connect(secretService(), mPromptPath, QStringLiteral("org.freedesktop.Secret.Prompt"), QStringLiteral("Completed"), this,
                         SLOT(onPromptCompleted(bool, QDBusVariant)))) {
            mPromptPath.clear();
            mOnCompleted = {};
            return false;
        }
        QDBusMessage msg = QDBusMessage::createMethodCall(secretService(), mPromptPath, QStringLiteral("org.freedesktop.Secret.Prompt"), QStringLiteral("Prompt"));
        msg << QString{};
        if (!bus.send(msg)) {
            cancel();
            return false;
        }
        return true;
    }

    void CSecretPromptWatcher::cancel() {
        if (!mPromptPath.isEmpty()) {
            QDBusConnection::sessionBus().disconnect(secretService(), mPromptPath, QStringLiteral("org.freedesktop.Secret.Prompt"), QStringLiteral("Completed"), this,
                                                     SLOT(onPromptCompleted(bool, QDBusVariant)));
            mPromptPath.clear();
        }
        mOnCompleted = {};
    }

    void CSecretPromptWatcher::onPromptCompleted(bool dismissed, const QDBusVariant& result) {
        TCompletedFn cb = std::move(mOnCompleted);
        cancel();
        if (cb)
            cb(dismissed, result);
    }

    std::vector<std::string> CNetworkKeyring::keyringAttributes(const SNetworkProfile& profile) {
        if (profile.protocol == ENetworkProtocol::Rclone)
            return {};
        const auto [host, hostPort]             = CNetworkService::splitServer(profile.server);
        const std::optional<std::uint16_t> port = profile.port ? profile.port : hostPort;
        std::string                        protoStr;
        switch (profile.protocol) {
            case ENetworkProtocol::Smb: protoStr = "smb"; break;
            case ENetworkProtocol::Webdav: protoStr = "http"; break;
            case ENetworkProtocol::Sftp: protoStr = "sftp"; break;
            case ENetworkProtocol::Ftp: protoStr = "ftp"; break;
            case ENetworkProtocol::Rclone: return {};
        }
        std::vector<std::string> args{
            "xdg:schema", std::string(kGvfsSchema), "server", std::string(host), "protocol", std::move(protoStr),
        };
        const std::string username = trimCopy(profile.username);
        if (!username.empty()) {
            args.emplace_back("user");
            args.push_back(username);
        }
        if (profile.protocol == ENetworkProtocol::Smb) {
            const std::string domain = trimCopy(profile.domain);
            if (!domain.empty()) {
                args.emplace_back("domain");
                args.push_back(domain);
            }
        }
        if (port) {
            args.emplace_back("port");
            args.push_back(std::to_string(*port));
        }
        return args;
    }

    std::optional<std::string> CNetworkKeyring::lookupPassword(const SNetworkProfile& profile) {
        if (profile.protocol == ENetworkProtocol::Rclone)
            return std::nullopt;
        registerSecretMetaTypes();
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return std::nullopt;

        const QDBusMessage sessionReply = bus.call(makeOpenSessionMsg(), QDBus::Block, kSecretTimeoutMs);
        if (sessionReply.type() != QDBusMessage::ReplyMessage || sessionReply.arguments().size() < 2)
            return std::nullopt;
        const QString sessionPath = demarshalObjectPath(sessionReply.arguments().at(1));
        if (sessionPath.isEmpty() || sessionPath == QLatin1StringView("/"))
            return std::nullopt;
        CScopedSecretSession session(sessionPath);

        const QDBusMessage   searchReply = bus.call(makeSearchItemsMsg(buildAttributeMap(profile)), QDBus::Block, kSecretTimeoutMs);
        if (searchReply.type() != QDBusMessage::ReplyMessage || searchReply.arguments().size() < 2)
            return std::nullopt;

        const TObjectPathList unlocked = demarshalObjectPathList(searchReply.arguments().at(0));
        const TObjectPathList locked   = demarshalObjectPathList(searchReply.arguments().at(1));

        QDBusObjectPath       targetItem;
        if (!unlocked.isEmpty()) {
            targetItem = unlocked.constFirst();
        } else if (!locked.isEmpty()) {
            const QDBusMessage unlockReply = bus.call(makeUnlockMsg({locked.constFirst()}), QDBus::Block, kSecretTimeoutMs);
            if (unlockReply.type() != QDBusMessage::ReplyMessage || unlockReply.arguments().isEmpty())
                return std::nullopt;
            const TObjectPathList nowUnlocked = demarshalObjectPathList(unlockReply.arguments().at(0));
            if (nowUnlocked.isEmpty())
                return std::nullopt;
            targetItem = nowUnlocked.constFirst();
        } else {
            return std::nullopt;
        }

        const QDBusMessage secretReply = bus.call(makeGetSecretsMsg({targetItem}, session.path()), QDBus::Block, kSecretTimeoutMs);
        return extractFirstSecret(secretReply);
    }

    bool CNetworkKeyring::storePassword(const SNetworkProfile& profile, std::string_view password) {
        if (password.empty() || profile.protocol == ENetworkProtocol::Rclone)
            return false;
        registerSecretMetaTypes();
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return false;

        const QDBusMessage sessionReply = bus.call(makeOpenSessionMsg(), QDBus::Block, kSecretTimeoutMs);
        if (sessionReply.type() != QDBusMessage::ReplyMessage || sessionReply.arguments().size() < 2)
            return false;
        const QString sessionPath = demarshalObjectPath(sessionReply.arguments().at(1));
        if (sessionPath.isEmpty() || sessionPath == QLatin1StringView("/"))
            return false;
        CScopedSecretSession session(sessionPath);

        (void)bus.call(makeUnlockMsg({QDBusObjectPath(defaultCollectionPath())}), QDBus::Block, kSecretTimeoutMs);

        const QByteArray   payload(password.data(), static_cast<qsizetype>(password.size()));
        const QDBusMessage createReply = bus.call(makeCreateItemMsg(profile, buildAttributeMap(profile), session.path(), payload), QDBus::Block, kSecretTimeoutMs);
        if (createReply.type() != QDBusMessage::ReplyMessage || createReply.arguments().isEmpty())
            return false;
        const QString createdPath = demarshalObjectPath(createReply.arguments().constFirst());
        return !createdPath.isEmpty() && createdPath != QLatin1StringView("/");
    }

    void CNetworkKeyring::clearPassword(const SNetworkProfile& profile) {
        registerSecretMetaTypes();
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return;

        const QDBusMessage searchReply = bus.call(makeSearchItemsMsg(buildAttributeMap(profile)), QDBus::Block, kSecretTimeoutMs);
        if (searchReply.type() != QDBusMessage::ReplyMessage || searchReply.arguments().size() < 2)
            return;

        TObjectPathList       items  = demarshalObjectPathList(searchReply.arguments().at(0));
        const TObjectPathList locked = demarshalObjectPathList(searchReply.arguments().at(1));
        if (!locked.isEmpty()) {
            const QDBusMessage unlockReply = bus.call(makeUnlockMsg(locked), QDBus::Block, kSecretTimeoutMs);
            if (unlockReply.type() == QDBusMessage::ReplyMessage && !unlockReply.arguments().isEmpty())
                items.append(demarshalObjectPathList(unlockReply.arguments().at(0)));
        }
        for (const QDBusObjectPath& item : items) {
            if (item.path().isEmpty() || item.path() == QLatin1StringView("/"))
                continue;
            const QDBusMessage delMsg = QDBusMessage::createMethodCall(secretService(), item.path(), QStringLiteral("org.freedesktop.Secret.Item"), QStringLiteral("Delete"));
            (void)bus.call(delMsg, QDBus::Block, kSecretTimeoutMs);
        }
    }

    void CNetworkKeyring::startLookupPassword(const SNetworkProfile& profile, std::move_only_function<void(std::optional<std::string>)> onFinished) {
        if (profile.protocol == ENetworkProtocol::Rclone) {
            if (onFinished)
                onFinished(std::nullopt);
            return;
        }
        registerSecretMetaTypes();
        const TSecretAttributes attrs = buildAttributeMap(profile);
        runOnMainThread([attrs, onFinished = std::move(onFinished)]() mutable {
            QCoreApplication* app = QCoreApplication::instance();
            if (app == nullptr || !QDBusConnection::sessionBus().isConnected()) {
                if (onFinished)
                    onFinished(std::nullopt);
                return;
            }
            auto state      = std::make_shared<SAsyncSecretState>();
            state->onLookup = std::move(onFinished);
            auto* timer     = new QTimer(app);
            timer->setSingleShot(true);
            state->timer = timer;
            QObject::connect(timer, &QTimer::timeout, timer, [state]() { state->completeLookup(std::nullopt); });
            timer->start(kSecretTimeoutMs);

            auto fetchItem = [state](const QDBusObjectPath& item) {
                if (state->finished)
                    return;
                asyncSessionCall(makeGetSecretsMsg({item}, state->sessionPath), kSecretTimeoutMs,
                                 [state](const QDBusMessage& secretReply) { state->completeLookup(extractFirstSecret(secretReply)); });
            };

            asyncSessionCall(makeOpenSessionMsg(), kSecretTimeoutMs, [state, attrs, fetchItem = std::move(fetchItem)](const QDBusMessage& sessionReply) mutable {
                if (state->finished)
                    return;
                if (sessionReply.type() != QDBusMessage::ReplyMessage || sessionReply.arguments().size() < 2) {
                    state->completeLookup(std::nullopt);
                    return;
                }
                const QString sessionPath = demarshalObjectPath(sessionReply.arguments().at(1));
                if (sessionPath.isEmpty() || sessionPath == QLatin1StringView("/")) {
                    state->completeLookup(std::nullopt);
                    return;
                }
                state->sessionPath = sessionPath;

                asyncSessionCall(makeSearchItemsMsg(attrs), kSecretTimeoutMs, [state, fetchItem = std::move(fetchItem)](const QDBusMessage& searchReply) mutable {
                    if (state->finished)
                        return;
                    if (searchReply.type() != QDBusMessage::ReplyMessage || searchReply.arguments().size() < 2) {
                        state->completeLookup(std::nullopt);
                        return;
                    }
                    const TObjectPathList unlocked = demarshalObjectPathList(searchReply.arguments().at(0));
                    const TObjectPathList locked   = demarshalObjectPathList(searchReply.arguments().at(1));
                    if (!unlocked.isEmpty()) {
                        fetchItem(unlocked.constFirst());
                        return;
                    }
                    if (locked.isEmpty()) {
                        state->completeLookup(std::nullopt);
                        return;
                    }
                    asyncSessionCall(makeUnlockMsg({locked.constFirst()}), kSecretTimeoutMs, [state, fetchItem = std::move(fetchItem)](const QDBusMessage& unlockReply) mutable {
                        if (state->finished)
                            return;
                        if (unlockReply.type() != QDBusMessage::ReplyMessage || unlockReply.arguments().size() < 2) {
                            state->completeLookup(std::nullopt);
                            return;
                        }
                        const TObjectPathList nowUnlocked = demarshalObjectPathList(unlockReply.arguments().at(0));
                        if (!nowUnlocked.isEmpty()) {
                            fetchItem(nowUnlocked.constFirst());
                            return;
                        }
                        const QString promptPath = demarshalObjectPath(unlockReply.arguments().at(1));
                        if (promptPath.isEmpty() || promptPath == QLatin1StringView("/")) {
                            state->completeLookup(std::nullopt);
                            return;
                        }
                        if (state->timer)
                            state->timer->start(kPromptTimeoutMs);
                        auto* watcher        = new CSecretPromptWatcher(QCoreApplication::instance());
                        state->promptWatcher = watcher;
                        if (!watcher->start(promptPath, [state, fetchItem = std::move(fetchItem)](bool dismissed, const QDBusVariant& result) mutable {
                                if (state->finished || dismissed) {
                                    state->completeLookup(std::nullopt);
                                    return;
                                }
                                const TObjectPathList prompted = demarshalObjectPathList(result.variant());
                                if (prompted.isEmpty()) {
                                    state->completeLookup(std::nullopt);
                                    return;
                                }
                                fetchItem(prompted.constFirst());
                            })) {
                            state->completeLookup(std::nullopt);
                        }
                    });
                });
            });
        });
    }

    void CNetworkKeyring::startStorePassword(const SNetworkProfile& profile, std::string_view password, std::move_only_function<void(bool)> onFinished) {
        if (password.empty() || profile.protocol == ENetworkProtocol::Rclone) {
            if (onFinished)
                onFinished(false);
            return;
        }
        registerSecretMetaTypes();
        const TSecretAttributes attrs = buildAttributeMap(profile);
        const QByteArray        payload(password.data(), static_cast<qsizetype>(password.size()));
        runOnMainThread([profile, attrs, payload, onFinished = std::move(onFinished)]() mutable {
            QCoreApplication* app = QCoreApplication::instance();
            if (app == nullptr || !QDBusConnection::sessionBus().isConnected()) {
                if (onFinished)
                    onFinished(false);
                return;
            }
            auto state     = std::make_shared<SAsyncSecretState>();
            state->onStore = std::move(onFinished);
            auto* timer    = new QTimer(app);
            timer->setSingleShot(true);
            state->timer = timer;
            QObject::connect(timer, &QTimer::timeout, timer, [state]() { state->completeStore(false); });
            timer->start(kSecretTimeoutMs);

            auto createItem = [state, profile, attrs, payload]() {
                if (state->finished)
                    return;
                asyncSessionCall(makeCreateItemMsg(profile, attrs, state->sessionPath, payload), kSecretTimeoutMs, [state](const QDBusMessage& createReply) {
                    if (state->finished)
                        return;
                    if (createReply.type() != QDBusMessage::ReplyMessage || createReply.arguments().size() < 2) {
                        state->completeStore(false);
                        return;
                    }
                    const QString itemPath   = demarshalObjectPath(createReply.arguments().at(0));
                    const QString promptPath = demarshalObjectPath(createReply.arguments().at(1));
                    if (!itemPath.isEmpty() && itemPath != QLatin1StringView("/")) {
                        state->completeStore(true);
                        return;
                    }
                    if (promptPath.isEmpty() || promptPath == QLatin1StringView("/")) {
                        state->completeStore(false);
                        return;
                    }
                    if (state->timer)
                        state->timer->start(kPromptTimeoutMs);
                    auto* watcher        = new CSecretPromptWatcher(QCoreApplication::instance());
                    state->promptWatcher = watcher;
                    if (!watcher->start(promptPath, [state](bool dismissed, const QDBusVariant& result) {
                            if (state->finished || dismissed) {
                                state->completeStore(false);
                                return;
                            }
                            const QString created = demarshalObjectPath(result.variant());
                            state->completeStore(!created.isEmpty() && created != QLatin1StringView("/"));
                        })) {
                        state->completeStore(false);
                    }
                });
            };

            asyncSessionCall(makeOpenSessionMsg(), kSecretTimeoutMs, [state, createItem = std::move(createItem)](const QDBusMessage& sessionReply) mutable {
                if (state->finished)
                    return;
                if (sessionReply.type() != QDBusMessage::ReplyMessage || sessionReply.arguments().size() < 2) {
                    state->completeStore(false);
                    return;
                }
                const QString sessionPath = demarshalObjectPath(sessionReply.arguments().at(1));
                if (sessionPath.isEmpty() || sessionPath == QLatin1StringView("/")) {
                    state->completeStore(false);
                    return;
                }
                state->sessionPath = sessionPath;

                asyncSessionCall(makeUnlockMsg({QDBusObjectPath(defaultCollectionPath())}), kSecretTimeoutMs,
                                 [state, createItem = std::move(createItem)](const QDBusMessage& unlockReply) mutable {
                                     if (state->finished)
                                         return;
                                     if (unlockReply.type() != QDBusMessage::ReplyMessage || unlockReply.arguments().size() < 2) {
                                         state->completeStore(false);
                                         return;
                                     }
                                     const TObjectPathList nowUnlocked = demarshalObjectPathList(unlockReply.arguments().at(0));
                                     const QString         promptPath  = demarshalObjectPath(unlockReply.arguments().at(1));
                                     if (!nowUnlocked.isEmpty() || promptPath.isEmpty() || promptPath == QLatin1StringView("/")) {
                                         createItem();
                                         return;
                                     }
                                     if (state->timer)
                                         state->timer->start(kPromptTimeoutMs);
                                     auto* watcher        = new CSecretPromptWatcher(QCoreApplication::instance());
                                     state->promptWatcher = watcher;
                                     if (!watcher->start(promptPath, [state, createItem = std::move(createItem)](bool dismissed, const QDBusVariant&) mutable {
                                             if (state->finished || dismissed) {
                                                 state->completeStore(false);
                                                 return;
                                             }
                                             createItem();
                                         })) {
                                         state->completeStore(false);
                                     }
                                 });
            });
        });
    }

} // namespace loaf
