#pragma once

#include "qdbusmessage.h"
#include "qobject.h"
#include "qvariant.h"

#include <functional>
#include <string>

namespace loaf {

    // Observes UDisks2 Job D-Bus signals for live progress and cancellation metadata during formatting.
    // Ownership: Qt parent-child owned by QCoreApplication::instance(), cleaned up via deleteLater().
    class CUdisksJobWatcher : public QObject {
        Q_OBJECT

      public:
        using TJobUpdateFn = std::function<void(const std::string& jobPath, double progress, double rate, double etaSeconds, bool cancelable)>;

        explicit CUdisksJobWatcher(std::string targetObjectPath, TJobUpdateFn onUpdate, QObject* parent = nullptr);
        ~CUdisksJobWatcher() override;

        void start();
        void stop();

      private Q_SLOTS:
        void onInterfacesAdded(const QDBusMessage& message);
        void onPropertiesChanged(const QDBusMessage& message);

      private:
        void         inspectJobProperties(const std::string& jobPath, const QVariantMap& props);

        std::string  mTargetObjectPath;
        std::string  mActiveJobPath;
        TJobUpdateFn mOnUpdate;
        bool         mConnected = false;
    };

} // namespace loaf
