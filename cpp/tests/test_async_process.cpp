#include "../src/core/async_process.hpp"

#include "qeventloop.h"
#include "qtest.h"
#include "qtimer.h"

#include <atomic>
#include <memory>

namespace loaf {

    class CAsyncProcessTest : public QObject {
        Q_OBJECT

      private Q_SLOTS:
        void capturesStdoutAndStdin();
        void cancelsRunningProcess();
        void timesOutSlowProcess();
    };

    void CAsyncProcessTest::capturesStdoutAndStdin() {
        QEventLoop          loop;
        SAsyncProcessResult res;
        SAsyncProcessSpec   spec;
        spec.program   = QStringLiteral("cat");
        spec.stdinData = QByteArray("hello async");
        spec.timeoutMs = 5000;

        CAsyncProcess::start(std::move(spec), [&](SAsyncProcessResult out) {
            res = std::move(out);
            loop.quit();
        });
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();

        QVERIFY(res.ok);
        QVERIFY(!res.cancelled);
        QVERIFY(!res.timedOut);
        QCOMPARE(res.exitCode, 0);
        QCOMPARE(res.stdoutText, std::string("hello async"));
    }

    void CAsyncProcessTest::cancelsRunningProcess() {
        auto                cancelFlag = std::make_shared<std::atomic<bool>>(false);
        QEventLoop          loop;
        SAsyncProcessResult res;
        SAsyncProcessSpec   spec;
        spec.program    = QStringLiteral("sleep");
        spec.args       = {QStringLiteral("5")};
        spec.cancelFlag = cancelFlag;

        CAsyncProcess::start(std::move(spec), [&](SAsyncProcessResult out) {
            res = std::move(out);
            loop.quit();
        });
        QTimer::singleShot(50, &loop, [cancelFlag]() { cancelFlag->store(true, std::memory_order_relaxed); });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();

        QVERIFY(!res.ok);
        QVERIFY(res.cancelled);
    }

    void CAsyncProcessTest::timesOutSlowProcess() {
        QEventLoop          loop;
        SAsyncProcessResult res;
        SAsyncProcessSpec   spec;
        spec.program   = QStringLiteral("sleep");
        spec.args      = {QStringLiteral("5")};
        spec.timeoutMs = 80;

        CAsyncProcess::start(std::move(spec), [&](SAsyncProcessResult out) {
            res = std::move(out);
            loop.quit();
        });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();

        QVERIFY(!res.ok);
        QVERIFY(res.timedOut);
    }

} // namespace loaf

QTEST_GUILESS_MAIN(loaf::CAsyncProcessTest)
#include "test_async_process.moc"
