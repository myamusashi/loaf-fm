#pragma once

#include "../desktop/usbflash/Service.hpp"
#include "../utils/GuiDispatcher.hpp"

#include "qobject.h"
#include "qstring.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace loaf {

    class CDriveController;
    class COperationTracker;

    // Coordinates removable USB target discovery, image probing, and async flashing with COperationTracker.
    // Ownership: Qt parent-child owned by CLoafCore.
    class CUsbFlashController : public QObject {
        Q_OBJECT

      public:
        CUsbFlashController(COperationTracker* operationTracker, CDriveController* driveController, QObject* parent = nullptr);
        ~CUsbFlashController() override;

        [[nodiscard]] QString flashTargetsJson() const {
            return mFlashTargetsJson;
        }
        [[nodiscard]] QString flashImageJson() const {
            return mFlashImageJson;
        }
        [[nodiscard]] QString flashStateJson() const {
            return mFlashStateJson;
        }

        void refreshTargets();
        void probeImage(const QString& path);
        void startFlash(const QString& imagePath, const QString& targetDevice, bool verify, bool ejectAfter);
        void cancelFlash();
        void resetState();

      signals:
        void flashTargetsJsonChanged();
        void flashImageJsonChanged();
        void flashStateJsonChanged();
        void notify(const QString& kind, const QString& text);

      private:
        struct SFlashUiState {
            bool          active     = false;
            EFlashPhase   phase      = EFlashPhase::Idle;
            double        progress   = -1.0;
            std::uint64_t bytesDone  = 0;
            std::uint64_t bytesTotal = 0;
            double        speedBytes = 0.0;
            double        etaSeconds = -1.0;
            bool          verify     = true;
            bool          ejectAfter = false;
            bool          verified   = false;
            bool          ejected    = false;
            QString       imagePath;
            QString       imageName;
            QString       targetDevice;
            QString       targetName;
            QString       sha256;
            QString       error;
            QString       warning;
        };

        void                               publishState();
        [[nodiscard]] QString              targetDisplayName(const QString& device) const;

        COperationTracker*                 mOperationTracker = nullptr;
        CDriveController*                  mDriveController  = nullptr;
        std::vector<SFlashTarget>          mTargets;
        QString                            mFlashTargetsJson = QStringLiteral("[]");
        QString                            mFlashImageJson   = QStringLiteral("{}");
        QString                            mFlashStateJson   = QStringLiteral("{}");
        SFlashUiState                      mState;
        bool                               mTargetsActivated = false;
        std::uint64_t                      mProbeGeneration  = 0;
        std::int64_t                       mActiveOpId       = 0;
        std::shared_ptr<std::atomic<bool>> mCancelFlag;
        CGuiDispatcher                     mDispatcher;
    };

} // namespace loaf
