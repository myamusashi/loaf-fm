#include "../src/fs/pane/Location.hpp"
#include "../src/network/adb/FileOps.hpp"
#include "../src/network/adb/Service.hpp"
#include "../src/ui/sidebar/Model.hpp"

#include "qdir.h"
#include "qfile.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qtemporarydir.h"
#include "qtest.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

using namespace loaf;

class CAdbServiceTest : public QObject {
    Q_OBJECT

  private Q_SLOTS:
    void parsesAndBuildsAdbLocations();
    void rejectsInvalidSerialsAndTraversal();
    void quotesShellArgumentsSafely();
    void parsesAdbDevicesOutput();
    void parsesLsOutputFormats();
    void parsesDfAndTransferProgress();
    void exposesPushAndPullTransferPercentageViaPty();
    void integratesWithPaneLocationAndSidebar();
};

void CAdbServiceTest::parsesAndBuildsAdbLocations() {
    const auto loc = SAdbLocation::parse("adb://R58M123456A/sdcard/My%20Photos");
    QVERIFY(loc.has_value());
    QCOMPARE(loc->serial, std::string("R58M123456A"));
    QCOMPARE(loc->path, std::string("/sdcard/My Photos"));
    QCOMPARE(loc->url(), std::string("adb://R58M123456A/sdcard/My%20Photos"));
    QCOMPARE(loc->rootUrl(), std::string("adb://R58M123456A/"));
    QCOMPARE(loc->title(), std::string("My Photos"));
    QVERIFY(!loc->isRoot());

    const auto parent = loc->parent();
    QVERIFY(parent.has_value());
    QCOMPARE(parent->path, std::string("/sdcard"));
    const auto root = parent->parent();
    QVERIFY(root.has_value());
    QVERIFY(root->isRoot());
    QVERIFY(!root->parent().has_value());

    const auto child = parent->child("DCIM");
    QVERIFY(child.has_value());
    QCOMPARE(child->path, std::string("/sdcard/DCIM"));

    const auto crumbs = loc->breadcrumbs();
    QCOMPARE(crumbs.size(), std::size_t{3});
    QCOMPARE(crumbs[0].first, std::string("R58M123456A"));
    QCOMPARE(crumbs[0].second, std::string("adb://R58M123456A/"));
    QCOMPARE(crumbs[1].first, std::string("sdcard"));
    QCOMPARE(crumbs[2].first, std::string("My Photos"));
}

void CAdbServiceTest::rejectsInvalidSerialsAndTraversal() {
    QVERIFY(!CAdbService::isValidSerial(""));
    QVERIFY(!CAdbService::isValidSerial("bad;rm -rf /"));
    QVERIFY(!CAdbService::isValidSerial("bad/serial"));
    QVERIFY(CAdbService::isValidSerial("192.168.1.42:5555"));
    QVERIFY(CAdbService::isValidSerial("R58M123456A"));

    QVERIFY(!SAdbLocation::parse("adb://").has_value());
    QVERIFY(!SAdbLocation::parse("adb://R58M123/sdcard/../etc/passwd").has_value());
    QVERIFY(!SAdbLocation::parse("adb://R58M123/sdcard/..").has_value());
    QVERIFY(!SAdbLocation::parse("adb://R58M123/sdcard?query=1").has_value());
    QVERIFY(!SAdbLocation::parse("http://example.com").has_value());
}

void CAdbServiceTest::quotesShellArgumentsSafely() {
    QCOMPARE(CAdbService::shellQuote("/sdcard/My Folder"), std::optional<std::string>("'/sdcard/My Folder'"));
    QCOMPARE(CAdbService::shellQuote("/sdcard/it's $(id); `ls`"), std::optional<std::string>("'/sdcard/it'\\''s $(id); `ls`'"));
    QVERIFY(!CAdbService::shellQuote(std::string_view("bad\0arg", 7)).has_value());
}

void CAdbServiceTest::parsesAdbDevicesOutput() {
    const std::string out  = "* daemon not running; starting now at tcp:5037\n"
                             "* daemon started successfully\n"
                             "List of devices attached\n"
                             "R58M123456A            device usb:1-2 product:shiba model:Pixel_8 device:shiba transport_id:1\n"
                             "192.168.1.50:5555      unauthorized transport_id:2\n"
                             "emulator-5554          offline\n";
    const auto        devs = CAdbService::parseDevicesOutput(out);
    QCOMPARE(devs.size(), std::size_t{3});
    QCOMPARE(devs[0].serial, std::string("R58M123456A"));
    QCOMPARE(devs[0].state, std::string("device"));
    QCOMPARE(devs[0].model, std::string("Pixel_8"));
    QVERIFY(devs[0].isReady());
    QCOMPARE(devs[0].displayName(), std::string("Pixel 8 (ADB)"));
    QCOMPARE(devs[0].defaultEntryUrl(), std::string("adb://R58M123456A/sdcard"));

    QCOMPARE(devs[1].serial, std::string("192.168.1.50:5555"));
    QVERIFY(!devs[1].isReady());
    QCOMPARE(devs[1].displayName(), std::string("192.168.1.50:5555 (ADB · unauthorized)"));

    QCOMPARE(devs[2].serial, std::string("emulator-5554"));
    QVERIFY(!devs[2].isReady());
}

void CAdbServiceTest::parsesLsOutputFormats() {
    const SAdbLocation dir{"R58M123456A", "/sdcard"};
    const std::string  out     = "total 32\n"
                                 "drwxrwx--- 2 root everybody 4096 2026-03-14 09:30:12.123456789 +0000 .\n"
                                 "drwxrwx--- 2 root everybody 4096 2026-03-14 09:30:12.123456789 +0000 ..\n"
                                 "drwxrwx--- 2 root everybody 4096 2026-03-14 09:30:12.123456789 +0000 DCIM\n"
                                 "-rw-rw---- 1 u0_a1 media_rw 1048576 2026-03-14 09:30:12.000000000 +0000 My Vacation Photo.jpg\n"
                                 "-rw-rw---- 1 u0_a1 media_rw 12 2026-03-14 09:30 .nomedia\n"
                                 "lrwxrwxrwx 1 root root 21 2026-03-14 09:30:12.000000000 +0000 latest -> /sdcard/DCIM\n";
    const auto         entries = CAdbService::parseLsOutput(dir, out);
    QCOMPARE(entries.size(), std::size_t{4});

    QCOMPARE(entries[0].name, std::string("DCIM"));
    QVERIFY(entries[0].isDir);
    QCOMPARE(entries[0].path, std::string("adb://R58M123456A/sdcard/DCIM"));
    QVERIFY(entries[0].modified > 0);

    QCOMPARE(entries[1].name, std::string("My Vacation Photo.jpg"));
    QVERIFY(!entries[1].isDir);
    QCOMPARE(entries[1].size, std::uint64_t{1048576});
    QCOMPARE(entries[1].path, std::string("adb://R58M123456A/sdcard/My%20Vacation%20Photo.jpg"));

    QCOMPARE(entries[2].name, std::string(".nomedia"));
    QVERIFY(entries[2].isHidden);
    QCOMPARE(entries[2].size, std::uint64_t{12});

    QCOMPARE(entries[3].name, std::string("latest"));
    QVERIFY(entries[3].isSymlink);
}

void CAdbServiceTest::parsesDfAndTransferProgress() {
    const std::string dfOut = "Filesystem      1K-blocks     Used Available Use% Mounted on\n"
                              "/dev/fuse       115247104 42000000  73247104  37% /storage/emulated\n";
    const auto        usage = CAdbService::parseDfOutput(dfOut);
    QVERIFY(usage.has_value());
    QCOMPARE(usage->first, std::uint64_t{115247104ULL * 1024ULL});
    QCOMPARE(usage->second, std::uint64_t{73247104ULL * 1024ULL});

    QCOMPARE(CAdbService::parseTransferProgress("[ 42%] /sdcard/video.mp4"), std::optional<double>(0.42));
    QCOMPARE(CAdbService::parseTransferProgress("[ 10%] a\r[100%] b"), std::optional<double>(1.0));
    QCOMPARE(CAdbService::parseTransferProgress("\r\x1b[K[5%] /sdcard/a"), std::optional<double>(0.05));
    QCOMPARE(CAdbService::parseTransferProgress("\r\x1b[K[ 42%] /sdcard/dir/file.bin: 75%"), std::optional<double>(0.42));
    QVERIFY(!CAdbService::parseTransferProgress("[  ?%] /sdcard/a").has_value());
    QVERIFY(!CAdbService::parseTransferProgress("1 file pulled, 0 skipped.").has_value());
}

void CAdbServiceTest::exposesPushAndPullTransferPercentageViaPty() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString binDir  = tmp.path() + QStringLiteral("/bin");
    const QString destDir = tmp.path() + QStringLiteral("/dest");
    const QString srcFile = tmp.path() + QStringLiteral("/sample.bin");
    QVERIFY(QDir().mkpath(binDir));
    QVERIFY(QDir().mkpath(destDir));
    {
        QFile f(srcFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hello");
    }

    const QString fakeAdb = binDir + QStringLiteral("/adb");
    {
        QFile f(fakeAdb);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\n"
                "cmd=\"$3\"\n"
                "if [ \"$cmd\" = \"shell\" ]; then\n"
                "  exit 1\n"
                "fi\n"
                "if ! [ -t 1 ] || ! [ -t 2 ] || [ -z \"${TERM:-}\" ] || [ \"$TERM\" = \"dumb\" ]; then\n"
                "  printf 'not a smart tty\\n' >&2\n"
                "  exit 2\n"
                "fi\n"
                "case \"$*\" in\n"
                "  *fail.bin*)\n"
                "    printf '\\r\\033[K[ 12%%] /sdcard/fail.bin\\r\\033[Kadb: error: no space left\\n' >&2\n"
                "    exit 1\n"
                "    ;;\n"
                "esac\n"
                "printf '\\r\\033[K[ 2' >&2\n"
                "sleep 0.05\n"
                "printf '5%%] /sdcard/sample.bin' >&2\n"
                "sleep 0.05\n"
                "printf '\\r\\033[K[ 75%%] /sdcard/sample.bin' >&2\n"
                "sleep 0.05\n"
                "printf '\\r\\033[K[100%%] /sdcard/sample.bin\\n' >&2\n"
                "exit 0\n");
        QVERIFY(f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    }

    const QByteArray oldPath = qgetenv("PATH");
    struct SPathGuard {
        QByteArray saved;
        ~SPathGuard() {
            qputenv("PATH", saved);
        }
    } guard{oldPath};
    qputenv("PATH", binDir.toUtf8() + ":" + oldPath);

    auto runTransfer = [](std::vector<std::string> sources, std::string dest, std::vector<int>& percentsOut) {
        std::mutex                        mu;
        std::promise<SAdbTransferOutcome> done;
        auto                              fut    = done.get_future();
        auto                              cancel = std::make_shared<std::atomic<bool>>(false);
        CAdbFileOps::startTransfer(
            std::move(sources), std::move(dest), "copy", "replace", cancel,
            [&](double prog, const QString&) {
                std::lock_guard lock(mu);
                percentsOut.push_back(static_cast<int>(std::lround(prog * 100.0)));
            },
            [&](SAdbTransferOutcome outcome) { done.set_value(std::move(outcome)); });
        return fut.get();
    };

    std::vector<int> pushPercents;
    const auto       pushOutcome = runTransfer({srcFile.toStdString()}, "adb://R58M123456A/sdcard", pushPercents);
    QVERIFY2(pushOutcome.ok, pushOutcome.error.c_str());
    QVERIFY(std::ranges::find(pushPercents, 25) != pushPercents.end());
    QVERIFY(std::ranges::find(pushPercents, 75) != pushPercents.end());
    QVERIFY(std::ranges::find(pushPercents, 100) != pushPercents.end());

    std::vector<int> pullPercents;
    const auto       pullOutcome = runTransfer({"adb://R58M123456A/sdcard/sample.bin"}, destDir.toStdString(), pullPercents);
    QVERIFY2(pullOutcome.ok, pullOutcome.error.c_str());
    QVERIFY(std::ranges::find(pullPercents, 25) != pullPercents.end());
    QVERIFY(std::ranges::find(pullPercents, 75) != pullPercents.end());
    QVERIFY(std::ranges::find(pullPercents, 100) != pullPercents.end());

    std::vector<int> failPercents;
    const auto       failOutcome = runTransfer({"adb://R58M123456A/sdcard/fail.bin"}, destDir.toStdString(), failPercents);
    QVERIFY(!failOutcome.ok);
    QVERIFY(failOutcome.error.find("adb: error: no space left") != std::string::npos);
    QVERIFY(failOutcome.error.find("\x1b[") == std::string::npos);
    QVERIFY(failOutcome.error.find("[ 12%]") == std::string::npos);
}

void CAdbServiceTest::integratesWithPaneLocationAndSidebar() {
    const auto paneLoc = SPaneLocation::parse("adb://R58M123/sdcard/Downloads");
    QVERIFY(paneLoc.has_value());
    QCOMPARE(paneLoc->kind, ELocationKind::Adb);
    QCOMPARE(paneLoc->kindName(), QStringLiteral("adb"));
    QCOMPARE(paneLoc->displayName(), QStringLiteral("Downloads"));
    QVERIFY(!paneLoc->isReadOnly());
    QVERIFY(paneLoc->isRemote());
    const auto parent = paneLoc->parentLocation();
    QVERIFY(parent.has_value());
    QCOMPARE(parent->toString(), std::string("adb://R58M123/sdcard"));
    const QJsonDocument crumbsDoc = QJsonDocument::fromJson(paneLoc->breadcrumbsJson().toUtf8());
    QVERIFY(crumbsDoc.isArray());
    QCOMPARE(crumbsDoc.array().size(), 3);
    QCOMPARE(crumbsDoc.array().at(0).toObject().value(QStringLiteral("icon")).toString(), QStringLiteral("android-logo"));

    QJsonObject adbDrive;
    adbDrive.insert(QStringLiteral("name"), QStringLiteral("Pixel 8 (ADB)"));
    adbDrive.insert(QStringLiteral("device"), QStringLiteral("adb://R58M123/sdcard"));
    adbDrive.insert(QStringLiteral("provider"), QStringLiteral("adb"));
    adbDrive.insert(QStringLiteral("is_external"), true);
    adbDrive.insert(QStringLiteral("icon"), QStringLiteral("android-logo"));
    const QString drivesJson = QString::fromUtf8(QJsonDocument(QJsonArray{adbDrive}).toJson(QJsonDocument::Compact));

    CSidebarModel model;
    model.rebuild(QStringLiteral("[]"), drivesJson, false, false, {}, {}, {});
    QVERIFY(model.indexOfId(QStringLiteral("device:adb://R58M123/sdcard")) >= 0);

    model.rebuild(QStringLiteral("[]"), drivesJson, true, false, {}, {}, {});
    QCOMPARE(model.indexOfId(QStringLiteral("device:adb://R58M123/sdcard")), -1);
}

QTEST_GUILESS_MAIN(CAdbServiceTest)
#include "TestAdbService.moc"
