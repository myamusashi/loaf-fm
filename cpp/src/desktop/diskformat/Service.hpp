#pragma once

#include "../../core/Error.hpp"
#include "../UdisksClient.hpp"

#include "qdbusmessage.h"
#include "qobject.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    enum class EFormatScope {
        Partition,
        WholeDisk,
    };

    enum class EPartitionTableScheme {
        Gpt,
        Dos,
    };

    enum class EFormatPhase {
        Idle,
        Preparing,
        Unmounting,
        Authorizing,
        Partitioning,
        Formatting,
        Remounting,
        Succeeded,
        Failed,
        Cancelled,
    };

    struct SFormatFilesystemSpec {
        std::string id;
        std::string displayName;
        std::string description;
        bool        supportsEncryption = false;
        bool        takeOwnership      = false;
        std::size_t maxLabelLength     = 16;
        bool        asciiOnlyLabel     = false;
        bool        available          = true;
        std::string missingUtility;

        bool        operator==(const SFormatFilesystemSpec&) const = default;
    };

    struct SFormatPartitionInfo {
        std::string              device;
        std::string              objectPath;
        std::string              diskDevice;
        std::string              label;
        std::string              fsType;
        std::uint32_t            partitionNumber = 0;
        std::uint64_t            sizeBytes       = 0;
        std::string              sizeStr;
        bool                     isEncrypted = false;
        bool                     isLocked    = false;
        std::string              cleartextDevice;
        std::vector<std::string> mountPoints;
        std::vector<std::string> unmountDevices;
        std::vector<std::string> lockDevices;

        bool                     operator==(const SFormatPartitionInfo&) const = default;
    };

    struct SFormatTarget {
        std::string                       device;
        std::string                       objectPath;
        std::string                       drivePath;
        std::string                       vendor;
        std::string                       model;
        std::string                       serial;
        std::string                       displayName;
        std::string                       connectionBus;
        std::string                       partitionTableType;
        std::string                       label;
        std::string                       fsType;
        std::uint64_t                     sizeBytes = 0;
        std::string                       sizeStr;
        std::vector<SFormatPartitionInfo> partitions;
        std::vector<std::string>          mountedSummary;
        std::vector<std::string>          unmountDevices;
        std::vector<std::string>          lockDevices;

        bool                              operator==(const SFormatTarget&) const = default;
    };

    struct SResolvedFormatTarget {
        std::string              device;
        std::string              objectPath;
        std::string              diskDevice;
        std::string              diskObjectPath;
        std::string              displayName;
        bool                     isPartition = false;
        std::vector<std::string> unmountDevices;
        std::vector<std::string> lockDevices;
    };

    struct SFormatRequest {
        EFormatScope          scope = EFormatScope::Partition;
        std::string           targetDevice;
        EPartitionTableScheme partitionTable = EPartitionTableScheme::Gpt;
        std::string           fsType         = "ext4";
        std::string           label;
        bool                  eraseZero    = false;
        bool                  encryptLuks2 = false;
        std::string           passphrase;
        bool                  remountAfter = true;
    };

    struct SFormatProgress {
        EFormatPhase phase           = EFormatPhase::Idle;
        double       progress        = -1.0;
        double       rateBytesPerSec = 0.0;
        double       etaSeconds      = -1.0;
        bool         cancelable      = false;
        std::string  jobObjectPath;
    };

    struct SFormatOutcome {
        std::string formattedDevice;
        std::string mountPoint;
        std::string fsType;
        std::string label;
        bool        encrypted = false;
        std::string warningJson;
    };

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

    // Validates format requests, filters removable-only targets, and orchestrates async UDisks2 formatting.
    class CDiskFormatService {
      public:
        using TProgressFn = std::function<void(const SFormatProgress&)>;
        using TFinishedFn = std::move_only_function<void(TResult<SFormatOutcome>)>;

        [[nodiscard]] static std::vector<SFormatFilesystemSpec> supportedFilesystems();
        [[nodiscard]] static const SFormatFilesystemSpec*       findFilesystemSpec(std::string_view fsType);
        [[nodiscard]] static std::string_view                   phaseName(EFormatPhase phase);
        [[nodiscard]] static std::string_view                   tableSchemeName(EPartitionTableScheme scheme);
        [[nodiscard]] static TResult<std::string>               validateLabel(std::string_view fsType, std::string_view label);
        [[nodiscard]] static TResult<void>                      validateRequest(const SFormatRequest& request);
        [[nodiscard]] static std::vector<SFormatTarget>         listFormatTargets(const SUdisksSnapshot& snapshot);
        [[nodiscard]] static TResult<SResolvedFormatTarget>     resolveFormatTarget(const SUdisksSnapshot& snapshot, EFormatScope scope, std::string_view requestedDevice);

        static void                                             probeFilesystems(std::move_only_function<void(std::vector<SFormatFilesystemSpec>)> onFinished);
        static void                                             startFormat(SFormatRequest request, TProgressFn onProgress, TFinishedFn onFinished);
        static void                                             cancelJob(std::string jobObjectPath);
    };

} // namespace loaf
