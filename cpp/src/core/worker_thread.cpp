#include "worker_thread.hpp"

#include "qcoreapplication.h"

#include <utility>

namespace loaf {

    CWorkerThread::CWorkerThread() : mThread([this](std::stop_token stopToken) { runLoop(std::move(stopToken)); }) {}

    CWorkerThread::~CWorkerThread() {
        shutdown();
    }

    void CWorkerThread::postInteractive(TTask task) {
        if (!task)
            return;
        {
            std::scoped_lock lock(mMutex);
            if (mShuttingDown)
                return;
            mInteractiveQueue.push_back(std::move(task));
            mHasInteractive.store(true, std::memory_order_release);
        }
        mCv.notify_one();
    }

    void CWorkerThread::postInteractive(std::move_only_function<void()> task) {
        if (!task)
            return;
        postInteractive([fn = std::move(task)](std::stop_token) mutable { fn(); });
    }

    void CWorkerThread::postBulk(TTask task) {
        if (!task)
            return;
        {
            std::scoped_lock lock(mMutex);
            if (mShuttingDown)
                return;
            mBulkQueue.push_back(std::move(task));
        }
        mCv.notify_one();
    }

    void CWorkerThread::postBulk(std::move_only_function<void()> task) {
        if (!task)
            return;
        postBulk([fn = std::move(task)](std::stop_token) mutable { fn(); });
    }

    bool CWorkerThread::hasInteractivePending() const noexcept {
        return mHasInteractive.load(std::memory_order_acquire);
    }

    std::thread::id CWorkerThread::workerThreadId() const noexcept {
        return mThread.get_id();
    }

    void CWorkerThread::waitUntilIdle() {
        std::unique_lock lock(mMutex);
        mIdleCv.wait(lock, [this]() { return !mBusy && mInteractiveQueue.empty() && mBulkQueue.empty(); });
    }

    void CWorkerThread::shutdown() {
        {
            std::scoped_lock lock(mMutex);
            if (mShuttingDown)
                return;
            mShuttingDown = true;
            mInteractiveQueue.clear();
            mBulkQueue.clear();
            mHasInteractive.store(false, std::memory_order_release);
        }
        mThread.request_stop();
        mCv.notify_all();
        if (mThread.joinable())
            mThread.join();
        mIdleCv.notify_all();
    }

    CWorkerThread& CWorkerThread::shared() {
        static CWorkerThread               instance;
        [[maybe_unused]] static const bool registered = []() {
            qAddPostRoutine([]() { instance.shutdown(); });
            return true;
        }();
        return instance;
    }

    void CWorkerThread::runLoop(std::stop_token stopToken) {
        for (;;) {
            TTask task;
            {
                std::unique_lock lock(mMutex);
                mCv.wait(lock, stopToken, [this]() { return mShuttingDown || !mInteractiveQueue.empty() || !mBulkQueue.empty(); });
                if (mShuttingDown || stopToken.stop_requested()) {
                    mBusy = false;
                    mIdleCv.notify_all();
                    return;
                }
                if (!mInteractiveQueue.empty()) {
                    task = std::move(mInteractiveQueue.front());
                    mInteractiveQueue.pop_front();
                    mHasInteractive.store(!mInteractiveQueue.empty(), std::memory_order_release);
                } else if (!mBulkQueue.empty()) {
                    task = std::move(mBulkQueue.front());
                    mBulkQueue.pop_front();
                } else {
                    continue;
                }
                mBusy = true;
            }

            if (task)
                task(stopToken);

            {
                std::scoped_lock lock(mMutex);
                mBusy = false;
                if (mInteractiveQueue.empty() && mBulkQueue.empty())
                    mIdleCv.notify_all();
            }
        }
    }

} // namespace loaf
