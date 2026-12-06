#include "portal_service.hpp"

#include "native_bridge.hpp"

#include "qcoreapplication.h"
#include "qdbusconnection.h"
#include "qguiapplication.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qloggingcategory.h"
#include "qtimer.h"
#include "qwindow.h"

namespace loaf {

    Q_LOGGING_CATEGORY(lcPortal, "loaf.portal")

    namespace {

        void sendReply(const QDBusMessage& message, uint response, const QVariantMap& results) {
            QDBusMessage reply = message.createReply();
            reply << response << results;
            QDBusConnection::sessionBus().send(reply);
        }

    } // namespace

    CPortalService::CPortalService(CNativeBridge* nativeBridge) : QObject(nativeBridge) {
        CPortalDbusCodec::registerMetaTypes();
    }

    void CPortalService::setPortalOnly(bool portalOnly) {
        mPortalOnly = portalOnly;
    }

    bool CPortalService::registerService() {
        auto* host = new QObject(this);
        new CPortalFileChooserAdaptor(host, this);
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.registerService(QStringLiteral("org.freedesktop.impl.portal.desktop.loaf"))) {
            if (bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), host, QDBusConnection::ExportAdaptors))
                return true;
            bus.unregisterService(QStringLiteral("org.freedesktop.impl.portal.desktop.loaf"));
        }
        host->deleteLater();
        return false;
    }

    std::optional<CPortalService::SPendingRequest> CPortalService::takePending(const QString& handle) {
        const auto it = mPending.constFind(handle);
        if (it == mPending.constEnd())
            return std::nullopt;
        SPendingRequest taken = *it;
        mPending.erase(it);
        return taken;
    }

    void CPortalService::start(const QString& kind, const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title,
                               const QVariantMap& options, const QDBusMessage& message) {
        constexpr qsizetype kMaxPendingRequests = 32;
        message.setDelayedReply(true);
        const QString handlePath = handle.path();
        if (!portal::isValidDbusRequestHandle(handlePath.toStdString())) {
            qCWarning(lcPortal) << "rejecting invalid portal request handle:" << handlePath;
            sendReply(message, 2, QVariantMap());
            return;
        }
        if (mPending.size() >= kMaxPendingRequests) {
            qCWarning(lcPortal) << "rejecting portal request: pending limit reached";
            sendReply(message, 2, QVariantMap());
            return;
        }
        if (mPending.contains(handlePath)) {
            qCWarning(lcPortal) << "rejecting duplicate portal request handle:" << handlePath;
            sendReply(message, 2, QVariantMap());
            return;
        }

        const QString     requestJson = CPortalDbusCodec::buildRequestJson(kind, handlePath, appId, parentWindow, title, options);
        const std::string normalized  = portal::normalizeRequestJson(requestJson.toStdString());
        const QJsonObject envelope    = QJsonDocument::fromJson(QByteArray::fromStdString(normalized)).object();
        if (!envelope.value(QStringLiteral("ok")).toBool(false)) {
            qCWarning(lcPortal) << "rejecting portal" << kind << "request:" << envelope.value(QStringLiteral("error")).toString();
            sendReply(message, 2, QVariantMap());
            return;
        }
        const QString spec = QString::fromUtf8(QJsonDocument(envelope.value(QStringLiteral("spec")).toObject()).toJson(QJsonDocument::Compact));

        mPending.insert(handlePath, SPendingRequest{message, nullptr});
        beginRequest(handlePath, spec);
    }

    void CPortalService::beginRequest(const QString& handle, const QString& spec) {
        auto* host = new QObject(this);
        new CPortalRequestAdaptor(host, this, handle);
        if (!QDBusConnection::sessionBus().registerObject(handle, host, QDBusConnection::ExportAdaptors)) {
            qCWarning(lcPortal) << "could not export portal request object at" << handle;
            if (auto pending = takePending(handle))
                sendReply(pending->reply, 2, QVariantMap());
            host->deleteLater();
            return;
        }
        if (auto it = mPending.find(handle); it != mPending.end())
            it->requestObject = host;
        Q_EMIT pickerRequested(handle, spec);
    }

    void CPortalService::respond(const QString& handle, uint code, const QString& resultsJson) {
        auto pending = takePending(handle);
        if (!pending)
            return;
        sendReply(pending->reply, code, CPortalDbusCodec::resultsFromJson(resultsJson));
        finishRequest(handle, pending->requestObject, false);
    }

    void CPortalService::closeRequest(const QString& handle) {
        auto pending = takePending(handle);
        if (!pending)
            return;
        sendReply(pending->reply, 2, QVariantMap());
        finishRequest(handle, pending->requestObject, true);
    }

    void CPortalService::finishRequest(const QString& handle, QObject* requestObject, bool dismissed) {
        QDBusConnection::sessionBus().unregisterObject(handle, QDBusConnection::UnregisterNode);
        if (requestObject != nullptr)
            requestObject->deleteLater();
        if (dismissed)
            Q_EMIT pickerDismissed(handle);
        if (mPortalOnly)
            QTimer::singleShot(300, this, &CPortalService::quitIfIdle);
    }

    void CPortalService::quitIfIdle() {
        if (!mPending.isEmpty())
            return;
        for (const QWindow* window : QGuiApplication::topLevelWindows()) {
            if (window->isVisible())
                return;
        }
        QCoreApplication::quit();
    }

    CPortalFileChooserAdaptor::CPortalFileChooserAdaptor(QObject* host, CPortalService* service) : QDBusAbstractAdaptor(host), mService(service) {}

    uint CPortalFileChooserAdaptor::version() const {
        return 4;
    }

    void CPortalFileChooserAdaptor::OpenFile(const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options,
                                             const QDBusMessage& message) {
        mService->start(QStringLiteral("open"), handle, appId, parentWindow, title, options, message);
    }

    void CPortalFileChooserAdaptor::SaveFile(const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options,
                                             const QDBusMessage& message) {
        mService->start(QStringLiteral("save"), handle, appId, parentWindow, title, options, message);
    }

    void CPortalFileChooserAdaptor::SaveFiles(const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options,
                                              const QDBusMessage& message) {
        mService->start(QStringLiteral("save-files"), handle, appId, parentWindow, title, options, message);
    }

    CPortalRequestAdaptor::CPortalRequestAdaptor(QObject* host, CPortalService* service, const QString& handle) : QDBusAbstractAdaptor(host), mService(service), mHandle(handle) {}

    void CPortalRequestAdaptor::Close(const QDBusMessage& message) {
        Q_UNUSED(message);
        mService->closeRequest(mHandle);
    }

} // namespace loaf
