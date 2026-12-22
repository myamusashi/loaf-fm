#pragma once

#include "../desktop/drive/Manager.hpp"
#include "../utils/GuiDispatcher.hpp"

#include "qobject.h"
#include "qstring.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace loaf {

    class CDeviceWatcher;

    // Watches block devices and dispatches async mount/unmount/eject/unlock/lock/rename actions.
    // Ownership: Qt parent-child owned by CLoafCore.
    class CDriveController : public QObject {
        Q_OBJECT

      public:
        explicit CDriveController(QObject* parent = nullptr);
        ~CDriveController() override;

        [[nodiscard]] QString drivesJson() const {
            return mDrivesJson;
        }

        void loadDrives();
        void mountDrive(const QString& device);
        void mountImage(const QString& imagePath);
        void unmountDrive(const QString& device);
        void ejectDrive(const QString& disk);
        void unlockDrive(const QString& device, const QString& password, bool remember);
        void lockDrive(const QString& cryptDevice);
        void renameDrive(const QString& device, const QString& label);

      signals:
        void drivesJsonChanged();
        void mountTableChanged();
        void notify(const QString& kind, const QString& text);
        void operationFinished(const QString& kind, bool ok, const QString& resultJson);
        void passwordRequired(const QString& json);

      private:
        void                                        emitDriveOutcome(const QString& action, const QString& device, bool ok, const QString& mountPoint, const QString& errorText);

        CDeviceWatcher*                             mDeviceWatcher = nullptr;
        std::vector<SDrive>                         mDrives;
        QString                                     mDrivesJson = QStringLiteral("[]");
        std::shared_ptr<std::atomic<std::uint64_t>> mLoadGeneration;
        CGuiDispatcher                              mDispatcher;
    };

} // namespace loaf
