#include "../src/core/worker_thread.hpp"

#include "qtest.h"

#include <atomic>
#include <chrono>
#include <latch>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace loaf {

    class CWorkerThreadTest : public QObject {
        Q_OBJECT

      private Q_SLOTS:
        void runsAllTasksOnSingleWorkerThread();
        void prioritizesInteractiveLaneOverBulk();
        void chunkedBulkJobYieldsToInteractiveTask();
        void drainInteractiveRunsMidBulkOnSameThread();
        void stopTokenCancelsRunningTaskAndDropsPendingOnShutdown();
    };

    void CWorkerThreadTest::runsAllTasksOnSingleWorkerThread() {
        CWorkerThread                worker;
        const std::thread::id        expectedId = worker.workerThreadId();
        std::mutex                   mtx;
        std::vector<std::thread::id> observed;

        for (int i = 0; i < 4; ++i) {
            worker.postInteractive([&]() {
                std::scoped_lock lock(mtx);
                observed.push_back(std::this_thread::get_id());
            });
            worker.postBulk([&]() {
                std::scoped_lock lock(mtx);
                observed.push_back(std::this_thread::get_id());
            });
        }

        worker.waitUntilIdle();
        QCOMPARE(observed.size(), std::size_t{8});
        for (const std::thread::id id : observed)
            QCOMPARE(id, expectedId);
    }

    void CWorkerThreadTest::prioritizesInteractiveLaneOverBulk() {
        CWorkerThread            worker;
        std::latch               entered(1);
        std::latch               release(1);
        std::mutex               mtx;
        std::vector<std::string> order;

        worker.postBulk([&]() {
            entered.count_down();
            release.wait();
        });
        entered.wait();

        worker.postBulk([&]() {
            std::scoped_lock lock(mtx);
            order.emplace_back("bulk-1");
        });
        worker.postBulk([&]() {
            std::scoped_lock lock(mtx);
            order.emplace_back("bulk-2");
        });
        worker.postInteractive([&]() {
            std::scoped_lock lock(mtx);
            order.emplace_back("interactive-1");
        });
        worker.postInteractive([&]() {
            std::scoped_lock lock(mtx);
            order.emplace_back("interactive-2");
        });
        QVERIFY(worker.hasInteractivePending());

        release.count_down();
        worker.waitUntilIdle();

        const std::vector<std::string> expected{"interactive-1", "interactive-2", "bulk-1", "bulk-2"};
        QCOMPARE(order, expected);
        QVERIFY(!worker.hasInteractivePending());
    }

    void CWorkerThreadTest::chunkedBulkJobYieldsToInteractiveTask() {
        CWorkerThread            worker;
        std::latch               chunkOneDone(1);
        std::latch               interactiveQueued(1);
        std::mutex               mtx;
        std::vector<std::string> order;

        auto                     runChunk = [&](auto&& self, int step) -> void {
            {
                std::scoped_lock lock(mtx);
                order.push_back("bulk-" + std::to_string(step));
            }
            if (step == 0) {
                chunkOneDone.count_down();
                interactiveQueued.wait();
            }
            if (step + 1 < 3) {
                if (worker.hasInteractivePending()) {
                    worker.postBulk([&, next = step + 1, self]() { self(self, next); });
                    return;
                }
                self(self, step + 1);
            }
        };

        worker.postBulk([&]() { runChunk(runChunk, 0); });
        chunkOneDone.wait();
        worker.postInteractive([&]() {
            std::scoped_lock lock(mtx);
            order.emplace_back("interactive");
        });
        interactiveQueued.count_down();

        worker.waitUntilIdle();
        const std::vector<std::string> expected{"bulk-0", "interactive", "bulk-1", "bulk-2"};
        QCOMPARE(order, expected);
    }

    void CWorkerThreadTest::drainInteractiveRunsMidBulkOnSameThread() {
        CWorkerThread            worker;
        std::latch               midBulk(1);
        std::latch               interactivePosted(1);
        std::mutex               mtx;
        std::vector<std::string> order;
        std::thread::id          interactiveTid;

        worker.postBulk([&](std::stop_token) {
            {
                std::scoped_lock lock(mtx);
                order.emplace_back("bulk-before");
            }
            midBulk.count_down();
            interactivePosted.wait();
            worker.drainInteractiveIfPending();
            {
                std::scoped_lock lock(mtx);
                order.emplace_back("bulk-after");
            }
        });

        midBulk.wait();
        worker.postInteractive([&]() {
            interactiveTid = std::this_thread::get_id();
            std::scoped_lock lock(mtx);
            order.emplace_back("interactive");
        });
        interactivePosted.count_down();

        worker.waitUntilIdle();
        QCOMPARE(interactiveTid, worker.workerThreadId());
        const std::vector<std::string> expected{"bulk-before", "interactive", "bulk-after"};
        QCOMPARE(order, expected);
    }

    void CWorkerThreadTest::stopTokenCancelsRunningTaskAndDropsPendingOnShutdown() {
        CWorkerThread     worker;
        std::latch        started(1);
        std::atomic<bool> sawStop{false};
        std::atomic<bool> pendingRan{false};

        worker.postBulk([&](std::stop_token stopToken) {
            started.count_down();
            while (!stopToken.stop_requested())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            sawStop.store(true, std::memory_order_release);
        });
        started.wait();

        worker.postBulk([&]() { pendingRan.store(true, std::memory_order_release); });
        worker.postInteractive([&]() { pendingRan.store(true, std::memory_order_release); });

        worker.shutdown();
        QVERIFY(sawStop.load(std::memory_order_acquire));
        QVERIFY(!pendingRan.load(std::memory_order_acquire));

        // Posting after shutdown must be a safe no-op.
        worker.postInteractive([&]() { pendingRan.store(true, std::memory_order_release); });
        worker.postBulk([&]() { pendingRan.store(true, std::memory_order_release); });
        QVERIFY(!pendingRan.load(std::memory_order_acquire));
    }

} // namespace loaf

QTEST_GUILESS_MAIN(loaf::CWorkerThreadTest)
#include "test_worker_thread.moc"
