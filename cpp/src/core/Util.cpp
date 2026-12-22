#include "Util.hpp"

#include "WorkerThread.hpp"

#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <utility>

namespace loaf {

    void runInteractive(std::move_only_function<void()> task) {
        if (task)
            CWorkerThread::shared().postInteractive(std::move(task));
    }

    void runInteractive(std::move_only_function<void(std::stop_token)> task) {
        if (task)
            CWorkerThread::shared().postInteractive(std::move(task));
    }

    void runBulk(std::move_only_function<void()> task) {
        if (task)
            CWorkerThread::shared().postBulk(std::move(task));
    }

    void runBulk(std::move_only_function<void(std::stop_token)> task) {
        if (task)
            CWorkerThread::shared().postBulk(std::move(task));
    }

    bool hasInteractivePending() noexcept {
        return CWorkerThread::shared().hasInteractivePending();
    }

    void yieldToInteractive() {
        CWorkerThread::shared().drainInteractiveIfPending();
    }

    std::stop_token workerStopToken() noexcept {
        return CWorkerThread::currentStopToken();
    }

    bool workerStopRequested() noexcept {
        return CWorkerThread::currentStopToken().stop_requested();
    }

    void releaseUnusedHeap() {
#ifdef __GLIBC__
        (void)::malloc_trim(0);
#endif
    }

} // namespace loaf
