#pragma once

#include "../fs/diskusage/DiskUsageTree.hpp"
#include "GuiDispatcher.hpp"

#include "qobject.h"
#include "qstring.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>

namespace loaf {

    // Manages asynchronous disk usage scans on CWorkerThread with generation-based
    // cancellation, pending-scan coalescing, and in-memory tree caching for drilldown.
    // Ownership: QObject child of CLoafCore (or parented in tests).
    class CDiskUsageController : public QObject {
        Q_OBJECT

      public:
        explicit CDiskUsageController(QObject* parent = nullptr);
        ~CDiskUsageController() override;

        [[nodiscard]] bool    isSupported(const QString& path) const;
        int                   startScan(const QString& path);
        void                  cancel();
        [[nodiscard]] QString focusNode(int scanId, int nodeId) const;

      Q_SIGNALS:
        void progress(int scanId, const QString& infoJson);
        void ready(int scanId, const QString& focusJson);

      private:
        [[nodiscard]] static int                    scanIdFromGeneration(std::uint64_t generation) noexcept;
        void                                        runPending();

        std::shared_ptr<std::atomic<std::uint64_t>> mGeneration;
        std::optional<SDiskScanTree>                mTree;
        bool                                        mRunning = false;
        std::optional<std::filesystem::path>        mPendingRoot;
        CGuiDispatcher                              mDispatcher;
    };

} // namespace loaf
