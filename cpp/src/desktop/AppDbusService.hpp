#pragma once

#include "qdbusabstractadaptor.h"
#include "qobject.h"
#include "qstring.h"
#include "qstringlist.h"

class QTimer;

namespace loaf {

    class CAppDbusService;

    class CLoafAppAdaptor : public QDBusAbstractAdaptor {
        Q_OBJECT
        Q_CLASSINFO("D-Bus Interface", "io.github.m_uvex.Loaf")

      public:
        explicit CLoafAppAdaptor(QObject* host, CAppDbusService* service);

      public Q_SLOTS:
        void Open(const QStringList& paths, const QString& mode);

      private:
        CAppDbusService* mService = nullptr;
    };

    class CFileManager1Adaptor : public QDBusAbstractAdaptor {
        Q_OBJECT
        Q_CLASSINFO("D-Bus Interface", "org.freedesktop.FileManager1")

      public:
        explicit CFileManager1Adaptor(QObject* host, CAppDbusService* service);

      public Q_SLOTS:
        void ShowFolders(const QStringList& uris, const QString& startupId);
        void ShowItems(const QStringList& uris, const QString& startupId);
        void ShowItemProperties(const QStringList& uris, const QString& startupId);

      private:
        CAppDbusService* mService = nullptr;
    };

    // Session D-Bus single-instance & org.freedesktop.FileManager1 host + GVfs/kmtpd MTP signal bridge.
    // Ownership: Qt parent-child (parented to CNativeBridge).
    class CAppDbusService : public QObject {
        Q_OBJECT

      public:
        explicit CAppDbusService(QObject* parent = nullptr);

        [[nodiscard]] static QString     sanitizeOpenMode(const QString& mode);
        [[nodiscard]] static QStringList decodeOpenPaths(const QStringList& rawPaths);
        [[nodiscard]] static bool        forwardToRunningInstance(const QStringList& paths, const QString& mode);

        void                             registerServices();
        void                             connectMtpSignals();

        void                             dispatchOpen(const QStringList& paths, const QString& mode);

      Q_SIGNALS:
        void openRequested(const QStringList& paths, const QString& mode);
        void mtpDevicesChanged();

      private Q_SLOTS:
        void scheduleMtpRefresh();

      private:
        QTimer* mMtpDebounceTimer   = nullptr;
        bool    mServicesRegistered = false;
        bool    mMtpConnected       = false;
    };

} // namespace loaf
