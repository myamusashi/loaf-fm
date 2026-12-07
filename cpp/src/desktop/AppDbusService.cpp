#include "AppDbusService.hpp"

#include "portal/PortalFilter.hpp"

#include "qdbusconnection.h"
#include "qdbusmessage.h"

namespace loaf {
    namespace {

        constexpr const char* kServiceName    = "io.github.m_uvex.Loaf";
        constexpr const char* kObjectPath     = "/io/github/m_uvex/Loaf";
        constexpr const char* kInterfaceName  = "io.github.m_uvex.Loaf";
        constexpr const char* kFileManagerSvc = "org.freedesktop.FileManager1";
        constexpr const char* kFileManagerObj = "/org/freedesktop/FileManager1";

    } // namespace

    CLoafAppAdaptor::CLoafAppAdaptor(QObject* host, CAppDbusService* service) : QDBusAbstractAdaptor(host), mService(service) {}

    void CLoafAppAdaptor::Open(const QStringList& paths, const QString& mode) {
        mService->dispatchOpen(CAppDbusService::decodeOpenPaths(paths), mode);
    }

    CFileManager1Adaptor::CFileManager1Adaptor(QObject* host, CAppDbusService* service) : QDBusAbstractAdaptor(host), mService(service) {}

    void CFileManager1Adaptor::ShowFolders(const QStringList& uris, const QString& startupId) {
        (void)startupId;
        const QStringList decoded = CAppDbusService::decodeOpenPaths(uris);
        if (!decoded.isEmpty())
            mService->dispatchOpen(decoded, QStringLiteral("tab"));
    }

    void CFileManager1Adaptor::ShowItems(const QStringList& uris, const QString& startupId) {
        (void)startupId;
        const QStringList decoded = CAppDbusService::decodeOpenPaths(uris);
        if (!decoded.isEmpty())
            mService->dispatchOpen(decoded, QStringLiteral("select"));
    }

    void CFileManager1Adaptor::ShowItemProperties(const QStringList& uris, const QString& startupId) {
        (void)startupId;
        const QStringList decoded = CAppDbusService::decodeOpenPaths(uris);
        if (!decoded.isEmpty())
            mService->dispatchOpen(decoded, QStringLiteral("properties"));
    }

    CAppDbusService::CAppDbusService(QObject* parent) : QObject(parent) {}

    QString CAppDbusService::sanitizeOpenMode(const QString& mode) {
        if (mode == QLatin1StringView("tab") || mode == QLatin1StringView("window") || mode == QLatin1StringView("select") || mode == QLatin1StringView("properties") ||
            mode == QLatin1StringView("portal") || mode == QLatin1StringView("mini"))
            return mode;
        return QStringLiteral("tab");
    }

    QStringList CAppDbusService::decodeOpenPaths(const QStringList& rawPaths) {
        QStringList out;
        out.reserve(rawPaths.size());
        for (const QString& item : rawPaths) {
            if (item.isEmpty() || item.contains(QLatin1Char('\0')))
                continue;
            if (item.startsWith(QLatin1StringView("file://"))) {
                if (const auto decoded = portal::fileUriToPath(item.toStdString()))
                    out.append(QString::fromStdString(decoded->string()));
                continue;
            }
            out.append(item);
        }
        return out;
    }

    bool CAppDbusService::forwardToRunningInstance(const QStringList& paths, const QString& mode) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return false;
        QDBusMessage call =
            QDBusMessage::createMethodCall(QString::fromLatin1(kServiceName), QString::fromLatin1(kObjectPath), QString::fromLatin1(kInterfaceName), QStringLiteral("Open"));
        call << paths << sanitizeOpenMode(mode);
        const QDBusMessage reply = bus.call(call, QDBus::Block, 1500);
        return reply.type() == QDBusMessage::ReplyMessage;
    }

    void CAppDbusService::registerServices() {
        if (mServicesRegistered)
            return;
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return;

        auto* appHost = new QObject(this);
        new CLoafAppAdaptor(appHost, this);
        bus.registerObject(QString::fromLatin1(kObjectPath), appHost, QDBusConnection::ExportAdaptors);
        bus.registerService(QString::fromLatin1(kServiceName));

        auto* fmHost = new QObject(this);
        new CFileManager1Adaptor(fmHost, this);
        bus.registerObject(QString::fromLatin1(kFileManagerObj), fmHost, QDBusConnection::ExportAdaptors);
        bus.registerService(QString::fromLatin1(kFileManagerSvc));

        mServicesRegistered = true;
    }

    void CAppDbusService::connectMtpSignals() {
        if (mMtpConnected)
            return;
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return;
        bus.connect(QStringLiteral("org.kde.kmtpd5"), QStringLiteral("/modules/kmtpd"), QStringLiteral("org.kde.kmtp.Daemon"), QStringLiteral("devicesChanged"), this,
                    SIGNAL(mtpDevicesChanged()));
        mMtpConnected = true;
    }

    void CAppDbusService::dispatchOpen(const QStringList& paths, const QString& mode) {
        Q_EMIT openRequested(paths, mode);
    }

} // namespace loaf
