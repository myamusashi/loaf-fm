#include "OperationTracker.hpp"

#include "CoreHelpers.hpp"
#include "Util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace loaf {

    CProgressMonitor::CProgressMonitor(std::shared_ptr<std::atomic<bool>> cancelFlag, std::uint64_t totalBytes, std::function<void(double, const QString&)> onProgress) :
        mCancelFlag(std::move(cancelFlag)), mTotalBytes(totalBytes), mOnProgress(std::move(onProgress)), mStart(std::chrono::steady_clock::now()), mLastReport(mStart) {}

    bool CProgressMonitor::cancelled() const {
        return (mCancelFlag && mCancelFlag->load(std::memory_order_relaxed)) || workerStopRequested();
    }

    void CProgressMonitor::yield() {
        yieldToInteractive();
    }

    void CProgressMonitor::advance(std::uint64_t bytes, const std::filesystem::path&) {
        if (cancelled())
            return;
        mDoneBytes += bytes;
        const auto now = std::chrono::steady_clock::now();
        if (now - mLastReport < std::chrono::milliseconds(150))
            return;
        mLastReport        = now;
        const double secs  = std::chrono::duration<double>(now - mStart).count();
        const double speed = secs > 0.05 ? static_cast<double>(mDoneBytes) / secs : 0.0;
        const double prog  = mTotalBytes > 0 ? std::clamp(static_cast<double>(mDoneBytes) / static_cast<double>(mTotalBytes), 0.0, 1.0) : -1.0;
        if (mOnProgress && !cancelled())
            mOnProgress(prog, QString::fromStdString(formatSpeed(speed)));
    }

    COperationTracker::COperationTracker(QObject* parent) : QObject(parent) {}

    COperationTracker::~COperationTracker() {
        cancelAll();
    }

    std::int64_t COperationTracker::begin(const QString& title, std::shared_ptr<std::atomic<bool>>& cancelOut) {
        cancelOut       = std::make_shared<std::atomic<bool>>(false);
        std::int64_t id = 0;
        {
            std::lock_guard lock(mMutex);
            id = mNextId++;
            mActiveOps.push_back(SActiveOp{id, title, -1.0, {}, cancelOut});
        }
        publish();
        return id;
    }

    void COperationTracker::update(std::int64_t id, double progress, const QString& speed) {
        bool found = false;
        {
            std::lock_guard lock(mMutex);
            for (auto& op : mActiveOps) {
                if (op.id == id) {
                    op.progress = progress;
                    op.speed    = speed;
                    found       = true;
                    break;
                }
            }
        }
        if (found)
            publish();
    }

    void COperationTracker::end(std::int64_t id) {
        {
            std::lock_guard lock(mMutex);
            std::erase_if(mActiveOps, [id](const SActiveOp& op) { return op.id == id; });
        }
        publish();
    }

    void COperationTracker::cancel(std::int64_t opId) {
        std::lock_guard lock(mMutex);
        for (auto& op : mActiveOps) {
            if (op.id == opId && op.cancelFlag)
                op.cancelFlag->store(true, std::memory_order_relaxed);
        }
    }

    void COperationTracker::cancelAll() {
        std::lock_guard lock(mMutex);
        for (auto& op : mActiveOps) {
            if (op.cancelFlag)
                op.cancelFlag->store(true, std::memory_order_relaxed);
        }
    }

    void COperationTracker::publish() {
        QJsonArray arr;
        bool       nowBusy = false;
        {
            std::lock_guard lock(mMutex);
            nowBusy = !mActiveOps.empty();
            for (const auto& op : mActiveOps) {
                const int   percent = op.progress >= 0.0 ? static_cast<int>(std::lround(std::clamp(op.progress, 0.0, 1.0) * 100.0)) : -1;
                QJsonObject o;
                o.insert(QStringLiteral("id"), static_cast<qint64>(op.id));
                o.insert(QStringLiteral("title"), op.title);
                o.insert(QStringLiteral("progress"), op.progress);
                o.insert(QStringLiteral("percent"), percent);
                o.insert(QStringLiteral("speed"), op.speed);
                arr.append(o);
            }
        }
        mOperationsJson = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
        emit operationsJsonChanged();
        if (nowBusy != mBusy) {
            mBusy = nowBusy;
            emit busyChanged();
        }
    }

} // namespace loaf
