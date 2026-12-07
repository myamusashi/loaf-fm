#pragma once

#include "../fs/file/FileOperationRunner.hpp"

#include "qobject.h"
#include "qstring.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace loaf {

    class CProgressMonitor final : public ITransferMonitor {
      public:
        CProgressMonitor(std::shared_ptr<std::atomic<bool>> cancelFlag, std::uint64_t totalBytes, std::function<void(double, const QString&)> onProgress);

        [[nodiscard]] bool cancelled() const override;
        void               yield() override;
        void               advance(std::uint64_t bytes, const std::filesystem::path& currentPath) override;

      private:
        std::shared_ptr<std::atomic<bool>>          mCancelFlag;
        std::uint64_t                               mTotalBytes = 0;
        std::uint64_t                               mDoneBytes  = 0;
        std::function<void(double, const QString&)> mOnProgress;
        std::chrono::steady_clock::time_point       mStart;
        std::chrono::steady_clock::time_point       mLastReport;
    };

    // Tracks in-flight background operations, progress, busy state, and cancellation flags.
    // Ownership: Qt parent-child owned by CLoafCore.
    class COperationTracker : public QObject {
        Q_OBJECT

      public:
        explicit COperationTracker(QObject* parent = nullptr);
        ~COperationTracker() override;

        [[nodiscard]] QString operationsJson() const {
            return mOperationsJson;
        }
        [[nodiscard]] bool busy() const {
            return mBusy;
        }

        std::int64_t begin(const QString& title, std::shared_ptr<std::atomic<bool>>& cancelOut);
        void         update(std::int64_t id, double progress, const QString& speed);
        void         end(std::int64_t id);
        void         cancel(std::int64_t opId);
        void         cancelAll();

      signals:
        void operationsJsonChanged();
        void busyChanged();

      private:
        struct SActiveOp {
            std::int64_t                       id = 0;
            QString                            title;
            double                             progress = -1.0;
            QString                            speed;
            std::shared_ptr<std::atomic<bool>> cancelFlag;
        };

        void                   publish();

        mutable std::mutex     mMutex;
        std::int64_t           mNextId = 1;
        std::vector<SActiveOp> mActiveOps;
        QString                mOperationsJson = QStringLiteral("[]");
        bool                   mBusy           = false;
    };

} // namespace loaf
