#include "../src/core/LoafCore.hpp"
#include "../src/core/Util.hpp"
#include "../src/core/WorkerThread.hpp"
#include "../src/desktop/FileInfoProvider.hpp"
#include "../src/fs/diskusage/DiskUsageScanner.hpp"
#include "../src/fs/diskusage/DiskUsageTree.hpp"
#include "../src/graphics/DiskUsageChartItem.hpp"
#include "../src/ui/DiskUsageViewController.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qsignalspy.h"
#include "qtemporarydir.h"
#include "qtest.h"

#include <atomic>
#include <cmath>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace loaf {

    namespace {

        std::uint64_t expectedBlocksBytes(const std::filesystem::path& path) {
            struct stat st{};
            if (::lstat(path.c_str(), &st) != 0 || st.st_blocks <= 0)
                return 0;
            return static_cast<std::uint64_t>(st.st_blocks) * 512ULL;
        }

        void writeSparseFile(const std::filesystem::path& path, std::uint64_t logicalSize) {
            CScopedFd fd(::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644));
            QVERIFY(fd.isValid());
            QVERIFY(::lseek(fd.get(), static_cast<off_t>(logicalSize - 1ULL), SEEK_SET) == static_cast<off_t>(logicalSize - 1ULL));
            const char byte = 1;
            QCOMPARE(::write(fd.get(), &byte, 1), ssize_t{1});
        }

    } // namespace

    class CDiskUsageTest : public QObject {
        Q_OBJECT

      private slots:
        void nestedMountsIncludeBindMountsAndDecodePaths();
        void scansNestedHiddenHardlinksSymlinksAndSparseAllocatedBytes();
        void cancellationStopsScanAndReturnsNullopt();
        void unreadableSubdirYieldsPartialAndUnreadableRootFails();
        void ringsAndListAreBoundedAndValidationRejectsInvalidTargets();
        void itemInfoReportsDiskUsageSupported();
        void coreControllerAsyncScanFocusAndCancel();
        void viewControllerDrillsDownAndGoesBack();
        void chartItemGeometryAndHitTesting();
    };

    void CDiskUsageTest::nestedMountsIncludeBindMountsAndDecodePaths() {
        const std::string mounts = "/dev/root /mnt ext4 rw 0 0\n"
                                   "/dev/root /mnt/Bind\\040mount ext4 rw 0 0\n"
                                   "/dev/data /mnt/data ext4 rw 0 0\n"
                                   "/dev/other /mnt-other ext4 rw 0 0\n";
        const auto        nested = CDiskUsageScanner::nestedMountPoints("/mnt", mounts);
        QCOMPARE(nested.size(), std::size_t{2});
        QVERIFY(nested.contains("/mnt/Bind mount"));
        QVERIFY(nested.contains("/mnt/data"));
        QVERIFY(!nested.contains("/mnt"));
        QVERIFY(!nested.contains("/mnt-other"));
    }

    void CDiskUsageTest::scansNestedHiddenHardlinksSymlinksAndSparseAllocatedBytes() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path root(tmpDir.path().toStdString());
        const auto                  sub   = root / "sub";
        const auto                  empty = root / "empty";
        const auto                  deep  = sub / "deep";
        std::filesystem::create_directories(deep);
        std::filesystem::create_directories(empty);

        const auto alpha  = root / "alpha.bin";
        const auto hidden = root / ".hidden";
        QVERIFY(writeAtomic(alpha, std::string(8192, 'a')).has_value());
        QVERIFY(writeAtomic(hidden, std::string(4096, 'h')).has_value());

        // Hard link inside sub must be counted only once per scan.
        const auto hard = sub / "alpha-hardlink.bin";
        std::filesystem::create_hard_link(alpha, hard);

        // Sparse file: logical length 1 MiB, allocated blocks << logical.
        const auto sparse = deep / "sparse.bin";
        writeSparseFile(sparse, 1024ULL * 1024ULL);

        // Symlink loop and dangling external symlink must never be followed.
        std::filesystem::create_symlink(root, deep / "loop");
        std::filesystem::create_symlink(root.parent_path() / "nonexistent-outside-target", sub / "dangling");

        const auto never  = []() { return false; };
        const auto noop   = [](std::uint64_t, std::uint64_t, std::uint64_t, const std::filesystem::path&) {};
        const auto result = CDiskUsageScanner::scanTree(root, never, noop);
        QVERIFY(result.has_value());
        QCOMPARE(result->status, std::string("complete"));

        const std::uint64_t expectedAlloc   = expectedBlocksBytes(alpha) + expectedBlocksBytes(hidden) + expectedBlocksBytes(sparse);
        const std::uint64_t expectedLogical = 8192ULL + 4096ULL + (1024ULL * 1024ULL);

        const QJsonObject   rootFocus = result->focusJson(1, 0);
        QCOMPARE(rootFocus.value(QStringLiteral("valid")).toBool(), true);
        QCOMPARE(static_cast<std::uint64_t>(rootFocus.value(QStringLiteral("allocated_bytes")).toInteger()), expectedAlloc);
        QCOMPARE(static_cast<std::uint64_t>(rootFocus.value(QStringLiteral("logical_bytes")).toInteger()), expectedLogical);
        QVERIFY(expectedAlloc < expectedLogical);

        // Empty folder and hidden file are preserved in entries.
        const QJsonArray entries   = rootFocus.value(QStringLiteral("entries")).toArray();
        bool             sawEmpty  = false;
        bool             sawHidden = false;
        int              subId     = -1;
        for (const QJsonValue& val : entries) {
            const QJsonObject entry = val.toObject();
            const QString     name  = entry.value(QStringLiteral("name")).toString();
            if (name == QLatin1StringView("empty") && entry.value(QStringLiteral("is_dir")).toBool() && entry.value(QStringLiteral("allocated_bytes")).toInteger() == 0)
                sawEmpty = true;
            if (name == QLatin1StringView(".hidden"))
                sawHidden = true;
            if (name == QLatin1StringView("sub"))
                subId = entry.value(QStringLiteral("node_id")).toInt();
        }
        QVERIFY(sawEmpty);
        QVERIFY(sawHidden);
        QVERIFY(subId > 0);

        // Focus sub -> verify breadcrumbs & child focus without rescanning.
        const QJsonObject subFocus = result->focusJson(1, static_cast<std::size_t>(subId));
        const QJsonArray  crumbs   = subFocus.value(QStringLiteral("breadcrumbs")).toArray();
        QCOMPARE(crumbs.size(), 2);
        QCOMPARE(crumbs.at(0).toObject().value(QStringLiteral("node_id")).toInt(), 0);
        QCOMPARE(crumbs.at(1).toObject().value(QStringLiteral("node_id")).toInt(), subId);
    }

    void CDiskUsageTest::cancellationStopsScanAndReturnsNullopt() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path root(tmpDir.path().toStdString());
        for (int i = 0; i < 20; ++i) {
            const auto dir = root / ("d" + std::to_string(i));
            std::filesystem::create_directories(dir);
            QVERIFY(writeAtomic(dir / "f", "hello").has_value());
        }

        std::atomic<bool> cancelled{true};
        const auto        check = [&]() { return cancelled.load(std::memory_order_relaxed); };
        const auto        noop  = [](std::uint64_t, std::uint64_t, std::uint64_t, const std::filesystem::path&) {};
        const auto        res   = CDiskUsageScanner::scanTree(root, check, noop);
        QVERIFY(!res.has_value());
    }

    void CDiskUsageTest::unreadableSubdirYieldsPartialAndUnreadableRootFails() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path root   = std::filesystem::path(tmpDir.path().toStdString()) / "root";
        const auto                  locked = root / "locked";
        const auto                  okDir  = root / "ok";
        std::filesystem::create_directories(locked);
        std::filesystem::create_directories(okDir);
        QVERIFY(writeAtomic(locked / "secret", std::string(4096, 'x')).has_value());
        QVERIFY(writeAtomic(okDir / "visible", std::string(4096, 'v')).has_value());

        const auto never  = []() { return false; };
        const auto noop   = [](std::uint64_t, std::uint64_t, std::uint64_t, const std::filesystem::path&) {};
        const bool isRoot = (::geteuid() == 0);

        QCOMPARE(::chmod(locked.c_str(), 0000), 0);
        const auto partial = CDiskUsageScanner::scanTree(root, never, noop);
        QVERIFY(partial.has_value());
        if (!isRoot) {
            QCOMPARE(partial->status, std::string("partial"));
            QVERIFY(partial->errorCount >= 1ULL);
            QVERIFY(partial->nodes[0].hasError);
        }
        QCOMPARE(::chmod(locked.c_str(), 0755), 0);

        QCOMPARE(::chmod(root.c_str(), 0000), 0);
        const auto failed = CDiskUsageScanner::scanTree(root, never, noop);
        QVERIFY(failed.has_value());
        if (!isRoot)
            QCOMPARE(failed->status, std::string("failed"));
        QCOMPARE(::chmod(root.c_str(), 0755), 0);
    }

    void CDiskUsageTest::ringsAndListAreBoundedAndValidationRejectsInvalidTargets() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path root(tmpDir.path().toStdString());

        const auto                  file = root / "file.txt";
        QVERIFY(writeAtomic(file, "abc").has_value());
        QVERIFY(!CDiskUsageScanner::validateTarget(file).has_value());
        QVERIFY(!CDiskUsageScanner::validateTarget("relative/path").has_value());

        const auto link = root / "dir-link";
        std::filesystem::create_symlink(root, link);
        QVERIFY(!CDiskUsageScanner::validateTarget(link).has_value());

        const auto wide = root / "wide";
        std::filesystem::create_directories(wide);
        for (int i = 0; i < 80; ++i) {
            const auto d = wide / ("dir-" + std::to_string(i));
            std::filesystem::create_directories(d);
            QVERIFY(writeAtomic(d / "data", std::string(4096, 'z')).has_value());
        }

        const auto never = []() { return false; };
        const auto noop  = [](std::uint64_t, std::uint64_t, std::uint64_t, const std::filesystem::path&) {};
        const auto tree  = CDiskUsageScanner::scanTree(wide, never, noop);
        QVERIFY(tree.has_value());
        const QJsonObject focus = tree->focusJson(42, 0);
        QVERIFY(static_cast<std::size_t>(focus.value(QStringLiteral("rings")).toArray().size()) <= kDiskUsageMaxRingSegments);
        QCOMPARE(focus.value(QStringLiteral("entries")).toArray().size(), 80);

        // Verify list caps files at kDiskUsageMaxListEntries + 1 summary row while preserving folders.
        const auto manyFiles = root / "many";
        std::filesystem::create_directories(manyFiles / "keep_folder");
        for (int i = 0; i < 510; ++i)
            QVERIFY(writeAtomic(manyFiles / ("f" + std::to_string(i)), "x").has_value());
        const auto manyTree = CDiskUsageScanner::scanTree(manyFiles, never, noop);
        QVERIFY(manyTree.has_value());
        const QJsonArray manyEntries = manyTree->focusJson(7, 0).value(QStringLiteral("entries")).toArray();
        QCOMPARE(static_cast<std::size_t>(manyEntries.size()), kDiskUsageMaxListEntries + 2U);
        const QJsonObject summary = manyEntries.last().toObject();
        QCOMPARE(summary.value(QStringLiteral("is_summary")).toBool(), true);
        QCOMPARE(summary.value(QStringLiteral("node_id")).toInt(), -1);
    }

    void CDiskUsageTest::itemInfoReportsDiskUsageSupported() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path root(tmpDir.path().toStdString());
        const auto                  file = root / "regular.txt";
        const auto                  link = root / "link";
        QVERIFY(writeAtomic(file, "abc").has_value());
        std::filesystem::create_symlink(root, link);

        QCOMPARE(CFileInfoProvider::itemInfo(root).value(QStringLiteral("disk_usage_supported")).toBool(), true);
        QCOMPARE(CFileInfoProvider::itemInfo(file).value(QStringLiteral("disk_usage_supported")).toBool(), false);
        QCOMPARE(CFileInfoProvider::itemInfo(link).value(QStringLiteral("disk_usage_supported")).toBool(), false);
    }

    void CDiskUsageTest::coreControllerAsyncScanFocusAndCancel() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path root(tmpDir.path().toStdString());
        const auto                  alpha = root / "alpha";
        std::filesystem::create_directories(alpha);
        QVERIFY(writeAtomic(alpha / "data.bin", std::string(16384, 'a')).has_value());

        CLoafCore core;
        QVERIFY(core.is_disk_usage_supported(tmpDir.path()));
        QVERIFY(!core.is_disk_usage_supported(QStringLiteral("relative")));

        QSignalSpy readySpy(&core, &CLoafCore::disk_usage_ready);
        const int  scanId = core.start_disk_usage(tmpDir.path());
        QVERIFY(scanId > 0);
        QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, 5000);
        QCOMPARE(readySpy.at(0).at(0).toInt(), scanId);

        const QJsonObject focus = QJsonDocument::fromJson(readySpy.at(0).at(1).toString().toUtf8()).object();
        QCOMPARE(focus.value(QStringLiteral("valid")).toBool(), true);
        const QJsonArray entries = focus.value(QStringLiteral("entries")).toArray();
        QCOMPARE(entries.size(), 1);
        const int         alphaId  = entries.at(0).toObject().value(QStringLiteral("node_id")).toInt();
        const QJsonObject subFocus = QJsonDocument::fromJson(core.focus_disk_usage(scanId, alphaId).toUtf8()).object();
        QCOMPARE(subFocus.value(QStringLiteral("valid")).toBool(), true);
        QCOMPARE(subFocus.value(QStringLiteral("focus_name")).toString(), QStringLiteral("alpha"));

        // Invalid scanId returns valid=false.
        const QJsonObject stale = QJsonDocument::fromJson(core.focus_disk_usage(scanId + 1, 0).toUtf8()).object();
        QCOMPARE(stale.value(QStringLiteral("valid")).toBool(), false);

        core.cancel_disk_usage();
        const QJsonObject afterCancel = QJsonDocument::fromJson(core.focus_disk_usage(scanId, 0).toUtf8()).object();
        QCOMPARE(afterCancel.value(QStringLiteral("valid")).toBool(), false);
        CWorkerThread::shared().waitUntilIdle();
    }

    void CDiskUsageTest::viewControllerDrillsDownAndGoesBack() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path root(tmpDir.path().toStdString());
        const auto                  alpha = root / "alpha";
        std::filesystem::create_directories(alpha);
        QVERIFY(writeAtomic(alpha / "data.bin", std::string(16384, 'a')).has_value());

        CLoafCore                core;
        CDiskUsageViewController viewCtrl;
        viewCtrl.setCoreBackend(&core);

        viewCtrl.startScan(tmpDir.path());
        QVERIFY(viewCtrl.scanning());
        QTRY_VERIFY_WITH_TIMEOUT(!viewCtrl.scanning() && viewCtrl.hasResult(), 5000);
        QCOMPARE(viewCtrl.breadcrumbs().size(), 1);
        QCOMPARE(viewCtrl.entries().size(), 1);

        const int alphaId = viewCtrl.entries().at(0).toMap().value(QStringLiteral("node_id")).toInt();
        viewCtrl.focusNode(alphaId);
        QCOMPARE(viewCtrl.breadcrumbs().size(), 2);
        QCOMPARE(viewCtrl.focusData().value(QStringLiteral("focus_name")).toString(), QStringLiteral("alpha"));

        viewCtrl.goBack();
        QCOMPARE(viewCtrl.breadcrumbs().size(), 1);

        viewCtrl.reset();
        QVERIFY(!viewCtrl.hasResult());
        QCOMPARE(viewCtrl.activeScanId(), 0);
        CWorkerThread::shared().waitUntilIdle();
    }

    void CDiskUsageTest::chartItemGeometryAndHitTesting() {
        CDiskUsageChartItem chart;
        chart.setWidth(240.0);
        chart.setHeight(240.0);
        chart.setSegments(QVariantList{
            QVariantMap{
                {QStringLiteral("depth"), 0},
                {QStringLiteral("start_frac"), 0.0},
                {QStringLiteral("end_frac"), 0.5},
                {QStringLiteral("color_slot"), 0},
            },
            QVariantMap{
                {QStringLiteral("depth"), 0},
                {QStringLiteral("start_frac"), 0.5},
                {QStringLiteral("end_frac"), 1.0},
                {QStringLiteral("color_slot"), 1},
            },
            QVariantMap{
                {QStringLiteral("depth"), 1},
                {QStringLiteral("start_frac"), 0.0},
                {QStringLiteral("end_frac"), 0.25},
                {QStringLiteral("color_slot"), 0},
            },
        });

        QCOMPARE(chart.segmentIndexAt(chart.cx(), chart.cy()), -2);
        QCOMPARE(chart.segmentIndexAt(0.0, 0.0), -1);

        // Right side (angle 0 rad = frac 0.25) in depth 0 -> segment 0.
        const double r0 = chart.centerR() + chart.ringSpan() * 0.5;
        QCOMPARE(chart.segmentIndexAt(chart.cx() + r0, chart.cy()), 0);

        // Left side (angle pi rad = frac 0.75) in depth 0 -> segment 1.
        QCOMPARE(chart.segmentIndexAt(chart.cx() - r0, chart.cy()), 1);

        // Top-right (angle -pi/4 = frac 0.125) in depth 1 -> segment 2.
        const double r1  = chart.centerR() + chart.ringSpan() * 1.5;
        const double ang = -(std::numbers::pi * 0.25);
        QCOMPARE(chart.segmentIndexAt(chart.cx() + std::cos(ang) * r1, chart.cy() + std::sin(ang) * r1), 2);
    }

} // namespace loaf

QTEST_MAIN(loaf::CDiskUsageTest)
#include "TestDiskUsage.moc"
