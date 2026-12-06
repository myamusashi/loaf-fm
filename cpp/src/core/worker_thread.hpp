#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <stop_token>
#include <thread>

namespace loaf {

    // Single shared background worker thread with two FIFO priority lanes (interactive ahead of bulk).
    class CWorkerThread {
      public:
        using TTask = std::move_only_function<void(std::stop_token)>;

        CWorkerThread();
        ~CWorkerThread();

        CWorkerThread(const CWorkerThread&)                             = delete ("CWorkerThread owns a single std::jthread and cannot be copied");
        CWorkerThread& operator=(const CWorkerThread&)                  = delete ("CWorkerThread owns a single std::jthread and cannot be copied");
        CWorkerThread(CWorkerThread&&)                                  = delete ("CWorkerThread owns a single std::jthread and cannot be moved");
        CWorkerThread&                       operator=(CWorkerThread&&) = delete ("CWorkerThread owns a single std::jthread and cannot be moved");

        void                                 postInteractive(TTask task);
        void                                 postInteractive(std::move_only_function<void()> task);
        void                                 postBulk(TTask task);
        void                                 postBulk(std::move_only_function<void()> task);

        [[nodiscard]] bool                   hasInteractivePending() const noexcept;
        [[nodiscard]] std::thread::id        workerThreadId() const noexcept;
        void                                 drainInteractiveIfPending();
        void                                 waitUntilIdle();
        void                                 shutdown();

        [[nodiscard]] static CWorkerThread&  shared();
        [[nodiscard]] static std::stop_token currentStopToken() noexcept;

      private:
        void                        runLoop(std::stop_token stopToken);

        mutable std::mutex          mMutex;
        std::condition_variable_any mCv;
        std::condition_variable     mIdleCv;
        std::deque<TTask>           mInteractiveQueue;
        std::deque<TTask>           mBulkQueue;
        std::atomic<bool>           mHasInteractive{false};
        bool                        mBusy         = false;
        bool                        mShuttingDown = false;
        std::jthread                mThread;
    };

} // namespace loaf
