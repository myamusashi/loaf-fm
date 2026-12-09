#pragma once

#include "qobject.h"
#include "qset.h"
#include "qstring.h"

#include <functional>
#include <string>
#include <vector>

class QTimer;

namespace loaf {

    struct SAvahiServiceRecord {
        std::string name;
        std::string service;
        std::string host;
        std::string address;
    };

    // Browses and resolves _smb._tcp services via org.freedesktop.Avahi on the system D-Bus.
    // Ownership: Qt parent-child owned by QCoreApplication::instance(); self-deletes on completion.
    class CAvahiSmbBrowser : public QObject {
        Q_OBJECT

      public:
        using TCallback = std::move_only_function<void(std::vector<SAvahiServiceRecord>)>;

        static void                                           start(int timeoutMs, TCallback onFinished);
        [[nodiscard]] static std::vector<SAvahiServiceRecord> discoverSync(int timeoutMs);

      private slots:
        void onItemNew(int iface, int proto, const QString& name, const QString& type, const QString& domain, uint flags);
        void onAllForNow();
        void onFailure(const QString& error);

      private:
        CAvahiSmbBrowser(int timeoutMs, TCallback onFinished, QObject* parent);
        ~CAvahiSmbBrowser() override;

        void                             launch();
        void                             launchLegacyBrowser();
        void                             attachBrowser(const QString& browserPath, bool needsStart);
        void                             finish();

        int                              mTimeoutMs = 3500;
        TCallback                        mOnFinished;
        QTimer*                          mTimer = nullptr;
        QString                          mBrowserPath;
        QSet<QString>                    mSeenItems;
        std::vector<SAvahiServiceRecord> mRecords;
        int                              mPendingResolves = 0;
        bool                             mAllForNow       = false;
        bool                             mFinished        = false;
    };

} // namespace loaf
