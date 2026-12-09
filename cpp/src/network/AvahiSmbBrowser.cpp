#include "AvahiSmbBrowser.hpp"

#include "qcoreapplication.h"
#include "qdbusargument.h"
#include "qdbusconnection.h"
#include "qdbusextratypes.h"
#include "qdbusmessage.h"
#include "qdbuspendingcall.h"
#include "qeventloop.h"
#include "qmetaobject.h"
#include "qpointer.h"
#include "qthread.h"
#include "qtimer.h"

#include <chrono>
#include <future>
#include <memory>

namespace loaf {
    namespace {

        QString avahiService() {
            return QStringLiteral("org.freedesktop.Avahi");
        }

        QString avahiRootPath() {
            return QStringLiteral("/");
        }

        QString avahiBrowserIface() {
            return QStringLiteral("org.freedesktop.Avahi.ServiceBrowser");
        }

        QString extractObjectPath(const QVariant& value) {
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

        QDBusMessage makeBrowseMsg(const QString& iface, const QString& method) {
            QDBusMessage msg = QDBusMessage::createMethodCall(avahiService(), avahiRootPath(), iface, method);
            msg << qint32{-1} << qint32{-1} << QStringLiteral("_smb._tcp") << QString{} << quint32{0};
            return msg;
        }

    } // namespace

    void CAvahiSmbBrowser::start(int timeoutMs, TCallback onFinished) {
        QCoreApplication* app = QCoreApplication::instance();
        if (app == nullptr) {
            if (onFinished)
                onFinished({});
            return;
        }
        if (QThread::currentThread() != app->thread()) {
            QPointer<QCoreApplication> guard(app);
            QMetaObject::invokeMethod(
                app,
                [guard, timeoutMs, onFinished = std::move(onFinished)]() mutable {
                    if (!guard) {
                        if (onFinished)
                            onFinished({});
                        return;
                    }
                    auto* browser = new CAvahiSmbBrowser(timeoutMs, std::move(onFinished), guard.data());
                    browser->launch();
                },
                Qt::QueuedConnection);
            return;
        }
        auto* browser = new CAvahiSmbBrowser(timeoutMs, std::move(onFinished), app);
        browser->launch();
    }

    std::vector<SAvahiServiceRecord> CAvahiSmbBrowser::discoverSync(int timeoutMs) {
        QCoreApplication* app = QCoreApplication::instance();
        if (app == nullptr || !QDBusConnection::systemBus().isConnected())
            return {};

        if (QThread::currentThread() == app->thread()) {
            std::vector<SAvahiServiceRecord> out;
            QEventLoop                       loop;
            bool                             done = false;
            start(timeoutMs, [&out, &loop, &done](std::vector<SAvahiServiceRecord> recs) {
                out  = std::move(recs);
                done = true;
                loop.quit();
            });
            if (!done)
                loop.exec();
            return out;
        }

        auto promise = std::make_shared<std::promise<std::vector<SAvahiServiceRecord>>>();
        auto future  = promise->get_future();
        start(timeoutMs, [promise](std::vector<SAvahiServiceRecord> recs) { promise->set_value(std::move(recs)); });
        if (future.wait_for(std::chrono::milliseconds(timeoutMs + 500)) == std::future_status::ready)
            return future.get();
        return {};
    }

    CAvahiSmbBrowser::CAvahiSmbBrowser(int timeoutMs, TCallback onFinished, QObject* parent) :
        QObject(parent), mTimeoutMs(timeoutMs > 0 ? timeoutMs : 3500), mOnFinished(std::move(onFinished)), mTimer(new QTimer(this)) {
        mTimer->setSingleShot(true);
        connect(mTimer, &QTimer::timeout, this, &CAvahiSmbBrowser::finish);
    }

    CAvahiSmbBrowser::~CAvahiSmbBrowser() {
        if (!mBrowserPath.isEmpty()) {
            QDBusConnection bus = QDBusConnection::systemBus();
            bus.disconnect(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("ItemNew"), this, SLOT(onItemNew(int, int, QString, QString, QString, uint)));
            bus.disconnect(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("AllForNow"), this, SLOT(onAllForNow()));
            bus.disconnect(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("Failure"), this, SLOT(onFailure(QString)));
            if (bus.isConnected())
                (void)bus.send(QDBusMessage::createMethodCall(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("Free")));
            mBrowserPath.clear();
        }
    }

    void CAvahiSmbBrowser::launch() {
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected()) {
            finish();
            return;
        }
        mTimer->start(mTimeoutMs);

        const QDBusPendingCall     pending = bus.asyncCall(makeBrowseMsg(QStringLiteral("org.freedesktop.Avahi.Server2"), QStringLiteral("ServiceBrowserPrepare")), mTimeoutMs);
        auto*                      watcher = new QDBusPendingCallWatcher(pending, this);
        QPointer<CAvahiSmbBrowser> guard(this);
        connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [guard](QDBusPendingCallWatcher* self) {
            const QDBusMessage reply = self->reply();
            self->deleteLater();
            if (!guard || guard->mFinished)
                return;
            if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
                guard->attachBrowser(extractObjectPath(reply.arguments().constFirst()), true);
                return;
            }
            const QString errName = reply.errorName();
            if (errName == QLatin1StringView("org.freedesktop.DBus.Error.UnknownInterface") || errName == QLatin1StringView("org.freedesktop.DBus.Error.UnknownMethod")) {
                guard->launchLegacyBrowser();
                return;
            }
            guard->finish();
        });
    }

    void CAvahiSmbBrowser::launchLegacyBrowser() {
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected()) {
            finish();
            return;
        }
        const QDBusPendingCall     pending = bus.asyncCall(makeBrowseMsg(QStringLiteral("org.freedesktop.Avahi.Server"), QStringLiteral("ServiceBrowserNew")), mTimeoutMs);
        auto*                      watcher = new QDBusPendingCallWatcher(pending, this);
        QPointer<CAvahiSmbBrowser> guard(this);
        connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [guard](QDBusPendingCallWatcher* self) {
            const QDBusMessage reply = self->reply();
            self->deleteLater();
            if (!guard || guard->mFinished)
                return;
            if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty())
                guard->attachBrowser(extractObjectPath(reply.arguments().constFirst()), false);
            else
                guard->finish();
        });
    }

    void CAvahiSmbBrowser::attachBrowser(const QString& browserPath, bool needsStart) {
        if (browserPath.isEmpty() || browserPath == QLatin1StringView("/")) {
            finish();
            return;
        }
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected()) {
            finish();
            return;
        }
        mBrowserPath = browserPath;
        bus.connect(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("ItemNew"), this, SLOT(onItemNew(int, int, QString, QString, QString, uint)));
        bus.connect(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("AllForNow"), this, SLOT(onAllForNow()));
        bus.connect(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("Failure"), this, SLOT(onFailure(QString)));

        if (needsStart) {
            const QDBusMessage         startMsg = QDBusMessage::createMethodCall(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("Start"));
            const QDBusPendingCall     pending  = bus.asyncCall(startMsg, mTimeoutMs);
            auto*                      watcher  = new QDBusPendingCallWatcher(pending, this);
            QPointer<CAvahiSmbBrowser> guard(this);
            connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [guard](QDBusPendingCallWatcher* self) {
                const QDBusMessage reply = self->reply();
                self->deleteLater();
                if (!guard || guard->mFinished)
                    return;
                if (reply.type() != QDBusMessage::ReplyMessage)
                    guard->finish();
            });
        }
    }

    void CAvahiSmbBrowser::onItemNew(int iface, int proto, const QString& name, const QString& type, const QString& domain, uint) {
        if (mFinished)
            return;
        const QString key = QStringLiteral("%1|%2|%3|%4|%5").arg(iface).arg(proto).arg(name, type, domain);
        if (mSeenItems.contains(key))
            return;
        mSeenItems.insert(key);

        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return;

        ++mPendingResolves;
        QDBusMessage msg = QDBusMessage::createMethodCall(avahiService(), avahiRootPath(), QStringLiteral("org.freedesktop.Avahi.Server"), QStringLiteral("ResolveService"));
        msg << qint32{iface} << qint32{proto} << name << type << domain << qint32{-1} << quint32{0};
        const QDBusPendingCall     pending = bus.asyncCall(msg, mTimeoutMs);
        auto*                      watcher = new QDBusPendingCallWatcher(pending, this);
        QPointer<CAvahiSmbBrowser> guard(this);
        connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [guard](QDBusPendingCallWatcher* self) {
            const QDBusMessage reply = self->reply();
            self->deleteLater();
            if (!guard || guard->mFinished)
                return;
            if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() >= 8) {
                guard->mRecords.push_back(SAvahiServiceRecord{
                    .name    = reply.arguments().at(2).toString().toStdString(),
                    .service = reply.arguments().at(3).toString().toStdString(),
                    .host    = reply.arguments().at(5).toString().toStdString(),
                    .address = reply.arguments().at(7).toString().toStdString(),
                });
            }
            if (--guard->mPendingResolves <= 0 && guard->mAllForNow)
                guard->finish();
        });
    }

    void CAvahiSmbBrowser::onAllForNow() {
        if (mFinished)
            return;
        mAllForNow = true;
        if (mPendingResolves <= 0)
            finish();
    }

    void CAvahiSmbBrowser::onFailure(const QString&) {
        finish();
    }

    void CAvahiSmbBrowser::finish() {
        if (mFinished)
            return;
        mFinished = true;
        if (mTimer != nullptr)
            mTimer->stop();
        if (!mBrowserPath.isEmpty()) {
            QDBusConnection bus = QDBusConnection::systemBus();
            bus.disconnect(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("ItemNew"), this, SLOT(onItemNew(int, int, QString, QString, QString, uint)));
            bus.disconnect(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("AllForNow"), this, SLOT(onAllForNow()));
            bus.disconnect(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("Failure"), this, SLOT(onFailure(QString)));
            if (bus.isConnected())
                (void)bus.send(QDBusMessage::createMethodCall(avahiService(), mBrowserPath, avahiBrowserIface(), QStringLiteral("Free")));
            mBrowserPath.clear();
        }
        TCallback                        cb   = std::move(mOnFinished);
        std::vector<SAvahiServiceRecord> recs = std::move(mRecords);
        deleteLater();
        if (cb)
            cb(std::move(recs));
    }

} // namespace loaf
