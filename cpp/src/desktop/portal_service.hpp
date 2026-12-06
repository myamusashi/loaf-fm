#pragma once

#include "portal_dbus_codec.hpp"
#include "portal_filter.hpp"
#include "portal_request_normalizer.hpp"

#include "qdbusabstractadaptor.h"
#include "qdbusextratypes.h"
#include "qdbusmessage.h"
#include "qmap.h"
#include "qobject.h"
#include "qpointer.h"
#include "qstring.h"
#include "qvariant.h"

#include <optional>

namespace loaf {

    class CNativeBridge;

    // Parented to CNativeBridge (Qt parent-child ownership).
    class CPortalService : public QObject {
        Q_OBJECT
      public:
        explicit CPortalService(CNativeBridge* nativeBridge);

        void               setPortalOnly(bool portalOnly);
        [[nodiscard]] bool registerService();

        void start(const QString& kind, const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options,
                   const QDBusMessage& message);
        void closeRequest(const QString& handle);
        void respond(const QString& handle, uint code, const QString& resultsJson);

      Q_SIGNALS:
        void pickerRequested(const QString& handle, const QString& specJson);
        void pickerDismissed(const QString& handle);

      private:
        struct SPendingRequest {
            QDBusMessage      reply;
            QPointer<QObject> requestObject;
        };

        void                                         beginRequest(const QString& handle, const QString& spec);
        void                                         finishRequest(const QString& handle, QObject* requestObject, bool dismissed);
        void                                         quitIfIdle();
        [[nodiscard]] std::optional<SPendingRequest> takePending(const QString& handle);

        bool                                         mPortalOnly = false;
        QMap<QString, SPendingRequest>               mPending;
    };

    class CPortalFileChooserAdaptor : public QDBusAbstractAdaptor {
        Q_OBJECT
        Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.FileChooser")
        Q_PROPERTY(uint version READ version CONSTANT)
      public:
        CPortalFileChooserAdaptor(QObject* host, CPortalService* service);
        [[nodiscard]] uint version() const;

      public Q_SLOTS:
        void OpenFile(const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options,
                      const QDBusMessage& message);
        void SaveFile(const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options,
                      const QDBusMessage& message);
        void SaveFiles(const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options,
                       const QDBusMessage& message);

      private:
        CPortalService* mService = nullptr;
    };

    class CPortalRequestAdaptor : public QDBusAbstractAdaptor {
        Q_OBJECT
        Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")
      public:
        CPortalRequestAdaptor(QObject* host, CPortalService* service, const QString& handle);

      public Q_SLOTS:
        void Close(const QDBusMessage& message);

      private:
        CPortalService* mService = nullptr;
        QString         mHandle;
    };

} // namespace loaf
