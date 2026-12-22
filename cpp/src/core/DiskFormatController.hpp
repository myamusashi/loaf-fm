#pragma once

#include "../desktop/diskformat/Service.hpp"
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

    // Coordinates removable disk/partition target discovery, filesystem probing, validation, and async formatting.
    // Ownership: Qt parent-child owned by CLoafCore.
    class CDiskFormatController : public QObject {
        Q_OBJECT

      public:
        CDiskFormatController(COperationTracker* operationTracker, CDriveController* driveController, QObject* parent = nullptr);
        ~CDiskFormatController() override;

        [[nodiscard]] QString formatTargetsJson() const {
            return mFormatTargetsJson;
        }
        [[nodiscard]] QString formatFilesystemsJson() const {
            return mFormatFilesystemsJson;
        }
        [[nodiscard]] QString formatStateJson() const {
            return mFormatStateJson;
        }

        void                  refreshTargets();
        [[nodiscard]] QString validateLabel(const QString& fsType, const QString& label) const;
        void startFormat(const QString& scope, const QString& targetDevice, const QString& partitionTable, const QString& fsType, const QString& label, bool eraseZero,
                         bool encryptLuks2, const QString& passphrase, bool remountAfter);
        void cancelFormat();
        void resetState();

      signals:
        void formatTargetsJsonChanged();
        void formatFilesystemsJsonChanged();
        void formatStateJsonChanged();
        void notify(const QString& kind, const QString& text);

      private:
        struct SFormatUiState {
            bool         active     = false;
            EFormatPhase phase      = EFormatPhase::Idle;
            double       progress   = -1.0;
            double       rateBytes  = 0.0;
            double       etaSeconds = -1.0;
            bool         cancelable = false;
            bool         eraseZero  = false;
            bool         encrypted  = false;
            QString      scope      = QStringLiteral("partition");
            QString      tableType  = QStringLiteral("gpt");
            QString      fsType     = QStringLiteral("ext4");
            QString      label;
            QString      targetDevice;
            QString      targetName;
            QString      formattedDevice;
            QString      mountPoint;
            QString      error;
            QString      warning;
            std::string  activeJobPath;
        };

        void                               publishFilesystems();
        void                               publishState();
        [[nodiscard]] QString              targetDisplayName(const QString& device) const;

        COperationTracker*                 mOperationTracker = nullptr;
        CDriveController*                  mDriveController  = nullptr;
        std::vector<SFormatTarget>         mTargets;
        std::vector<SFormatFilesystemSpec> mFilesystems;
        QString                            mFormatTargetsJson     = QStringLiteral("[]");
        QString                            mFormatFilesystemsJson = QStringLiteral("[]");
        QString                            mFormatStateJson       = QStringLiteral("{}");
        SFormatUiState                     mState;
        bool                               mTargetsActivated = false;
        bool                               mFsProbed         = false;
        std::int64_t                       mActiveOpId       = 0;
        std::shared_ptr<std::atomic<bool>> mCancelFlag;
        CGuiDispatcher                     mDispatcher;
    };

} // namespace loaf
