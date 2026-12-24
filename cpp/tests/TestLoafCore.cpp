#include "../src/core/AdminSnapshot.hpp"
#include "../src/core/CoreHelpers.hpp"
#include "../src/core/FileInspectionController.hpp"
#include "../src/core/FileOperationsController.hpp"
#include "../src/core/NetworkController.hpp"
#include "../src/core/OperationTracker.hpp"
#include "../src/core/PlacesController.hpp"
#include "../src/core/SettingsStore.hpp"
#include "../src/core/UndoStack.hpp"
#include "../src/core/Util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qsignalspy.h"
#include "qtemporarydir.h"
#include "qtest.h"

#include <algorithm>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

namespace loaf {

    class CLoafCoreTest : public QObject {
        Q_OBJECT

      private slots:
        void fileOperationsAcceptOnlyLocalPaths();
        void restoreAndTransferMessagesReportCounters();
        void networkBookmarkPlaces();
        void canonicalRemoteUriNormalizesSchemeHostAndTrailingSlash();
        void pathCompletion();
        void namesAreValidated();
        void batchRenameHandlesSwapsAndRollsBack();
        void formatSpeedAndEtaReadable();
        void adminCommandPreservesSpacesAndUnicodeWithoutShell();
        void pkexecExitCodesAreClassified();
        void undoRedoRenameAndCopyCycle();
        void undoRedoEmptyStackCopyTrashCyclicAndPartialFailure();
        void operationTrackerPublishesProgressBusyAndCancellation();
        void networkControllerMigratesLegacySmbAndRemovesAllProfiles();
        void networkControllerSavesUpdatesAndRemovesProfiles();
        void placesControllerHidesReordersAndResetsPlaces();
        void placesControllerReportsConnectedNetworkProfiles();
        void fileOperationsControllerCreatesRenamesAndChecksConflicts();
        void fileOperationsControllerFormatsReadOnlyPermissionErrors();
        void fileOperationsControllerDirSizeReportsItemsCount();
    };

    void CLoafCoreTest::fileOperationsAcceptOnlyLocalPaths() {
        const auto paths = parseLocalPaths(R"(["/tmp/local.txt", "mtp://2f74657374/Internal%20storage/file.txt", "relative.txt"])");
        QCOMPARE(paths, (std::vector<std::filesystem::path>{std::filesystem::path("/tmp/local.txt")}));
    }

    void CLoafCoreTest::restoreAndTransferMessagesReportCounters() {
        auto keyOf = [](const std::string& json) {
            return QJsonDocument::fromJson(QByteArray::fromStdString(json)).object().value(QStringLiteral("key")).toString().toStdString();
        };

        QCOMPARE(keyOf(restoreSuccessMessage(3, 1, std::nullopt)), std::string("outcome.restored-renamed"));
        QCOMPARE(keyOf(restoreSuccessMessage(1, 0, "a.txt")), std::string("outcome.restored"));
        QCOMPARE(keyOf(transferSuccessMessage("move", EMessageKey::OutcomeVerbMoved, 2, 1)), std::string("outcome.transferred-skipped"));
        QCOMPARE(keyOf(transferSuccessMessage("move", EMessageKey::OutcomeVerbMoved, 0, 2)), std::string("outcome.skipped-only"));
        QCOMPARE(keyOf(transferSuccessMessage("move", EMessageKey::OutcomeVerbMoved, 2, 0)), std::string("outcome.moved"));

        std::vector<SMessage> errs;
        errs.push_back(SMessage::key(EMessageKey::OutcomeItemFailed).text("a.txt").text("denied"));
        const std::string failed = SMessage::key(EMessageKey::OutcomeRestoreFailedRenamed).count(3).count(1).nested(SMessage::list(std::move(errs))).toJsonString();
        QCOMPARE(keyOf(failed), std::string("outcome.restore-failed-renamed"));
    }

    void CLoafCoreTest::networkBookmarkPlaces() {
        const auto v = networkPlaceFromBookmark(SBookmarkEntry{"sftp://user@example-nas/media", "Media"});
        QVERIFY(v.has_value());
        QCOMPARE(v->value(QStringLiteral("kind")).toString(), QStringLiteral("network"));
        QCOMPARE(v->value(QStringLiteral("id")).toString(), QStringLiteral("network:sftp://user@example-nas/media"));
        QCOMPARE(v->value(QStringLiteral("name")).toString(), SMessage::raw("Media").toQString());
        QCOMPARE(v->value(QStringLiteral("path")).toString(), QStringLiteral("sftp://user@example-nas/media"));

        const auto bare = networkPlaceFromBookmark(SBookmarkEntry{"ftp://nas/share", ""});
        QVERIFY(bare.has_value());
        QCOMPARE(bare->value(QStringLiteral("name")).toString(), SMessage::raw("ftp://nas/share").toQString());

        QVERIFY(!networkPlaceFromBookmark(SBookmarkEntry{"file:///home/x", ""}).has_value());
        QVERIFY(!networkPlaceFromBookmark(SBookmarkEntry{"not a uri", ""}).has_value());
    }

    void CLoafCoreTest::canonicalRemoteUriNormalizesSchemeHostAndTrailingSlash() {
        QCOMPARE(canonicalRemoteUri("SMB://Alice@NAS.EXAMPLE/share/"), canonicalRemoteUri("smb://Alice@nas.example/share"));
        QVERIFY(canonicalRemoteUri("smb://nas.example/share") != canonicalRemoteUri("smb://nas.example/other"));
    }

    void CLoafCoreTest::pathCompletion() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path d(tmpDir.path().toStdString());
        std::filesystem::create_directories(d / "Documents");
        std::filesystem::create_directories(d / "Downloads");
        std::filesystem::create_directories(d / "Music");
        QVERIFY(writeAtomic(d / "Mfile", std::string_view{""}).has_value());

        const std::string base = d.string();
        QCOMPARE(completePath(base + "/mu", false), base + "/Music/");
        QCOMPARE(completePath(base + "/Do", false), base + "/Do");
        QCOMPARE(completePath(base + "/Doc", false), base + "/Documents/");
        QCOMPARE(completePath(base + "/zz", false), base + "/zz");
    }

    void CLoafCoreTest::namesAreValidated() {
        QVERIFY(!validateName("").has_value());
        QVERIFY(!validateName("a/b").has_value());
        QVERIFY(!validateName("..").has_value());
        const auto ok = validateName("  ok.txt ");
        QVERIFY(ok.has_value());
        QCOMPARE(*ok, std::string("ok.txt"));
    }

    void CLoafCoreTest::batchRenameHandlesSwapsAndRollsBack() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path d(tmpDir.path().toStdString());
        QVERIFY(writeAtomic(d / "a", std::string_view{"A"}).has_value());
        QVERIFY(writeAtomic(d / "b", std::string_view{"B"}).has_value());

        const std::vector<std::pair<std::filesystem::path, std::filesystem::path>> swapPairs = {{d / "a", d / "b"}, {d / "b", d / "a"}};
        QVERIFY(batchRenamePairs(swapPairs).has_value());

        auto readAll = [](const std::filesystem::path& p) {
            std::ifstream in(p, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        QCOMPARE(readAll(d / "a"), std::string("B"));
        QCOMPARE(readAll(d / "b"), std::string("A"));

        QVERIFY(writeAtomic(d / "c", std::string_view{"C"}).has_value());
        const std::vector<std::pair<std::filesystem::path, std::filesystem::path>> conflictPairs = {{d / "a", d / "x"}, {d / "b", d / "c"}};
        QVERIFY(!batchRenamePairs(conflictPairs).has_value());
        QVERIFY(std::filesystem::exists(d / "a") && std::filesystem::exists(d / "b") && !std::filesystem::exists(d / "x"));

        const std::vector<std::pair<std::filesystem::path, std::filesystem::path>> dupPairs = {{d / "a", d / "y"}, {d / "b", d / "y"}};
        QVERIFY(!batchRenamePairs(dupPairs).has_value());
    }

    void CLoafCoreTest::formatSpeedAndEtaReadable() {
        QCOMPARE(formatSpeed(0.0), std::string(""));
        QCOMPARE(formatSpeed(512.0), std::string("512 B/s"));
        QCOMPARE(formatSpeed(2048.0), std::string("2 KB/s"));
        QCOMPARE(formatSpeed(15.5 * 1024.0 * 1024.0), std::string("15.5 MB/s"));
        QCOMPARE(formatEta(0), std::string(""));
        QCOMPARE(formatEta(42), std::string("42s left"));
        QCOMPARE(formatEta(125), std::string("2m 5s left"));
        QCOMPARE(formatEta(3660), std::string("1h 1m left"));
    }

    void CLoafCoreTest::adminCommandPreservesSpacesAndUnicodeWithoutShell() {
        const std::filesystem::path pkexec("/usr/bin/pkexec");
        const std::filesystem::path exe("/tmp/my loaf/loaf");
        const std::filesystem::path dir("/tmp/caf\xC3\xA9 folder/\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E");
        const std::string           snap = R"({"version":1,"settings":{}})";

        const auto                  cmd = buildAdminCommand(pkexec, exe, dir, snap);
        QVERIFY(!cmd.args.empty());
        QCOMPARE(cmd.args.front(), std::string("env"));
        const std::string expectedEnv = std::string(kAdminSettingsEnv) + "=" + snap;
        QVERIFY(std::ranges::find(cmd.args, expectedEnv) != cmd.args.end());
        const std::size_t n = cmd.args.size();
        QCOMPARE(cmd.args[n - 4], std::string("/tmp/my loaf/loaf"));
        QCOMPARE(cmd.args[n - 3], std::string("--new-window"));
        QCOMPARE(cmd.args[n - 2], std::string("--"));
        QCOMPARE(cmd.args[n - 1], dir.string());
    }

    void CLoafCoreTest::pkexecExitCodesAreClassified() {
        QVERIFY(!classifyPkexecExit(0).has_value());
        QVERIFY(classifyPkexecExit(126).has_value());
        QVERIFY(classifyPkexecExit(127).has_value());
        QVERIFY(classifyPkexecExit(1).has_value());
        QVERIFY(classifyPkexecExit(std::nullopt).has_value());
    }

    void CLoafCoreTest::undoRedoRenameAndCopyCycle() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path d(tmpDir.path().toStdString());
        const auto                  oldPath = d / "orig.txt";
        const auto                  newPath = d / "renamed.txt";
        QVERIFY(writeAtomic(oldPath, std::string_view{"data"}).has_value());
        std::filesystem::rename(oldPath, newPath);

        CUndoStack stack;
        stack.push(SUndoEntry{"Rename", SUndoRename{{{oldPath, newPath}}}});
        QVERIFY(stack.canUndo());
        QVERIFY(!stack.canRedo());

        QVERIFY(stack.undo().has_value());
        QVERIFY(std::filesystem::exists(oldPath));
        QVERIFY(!std::filesystem::exists(newPath));
        QVERIFY(stack.canRedo());

        QVERIFY(stack.redo().has_value());
        QVERIFY(!std::filesystem::exists(oldPath));
        QVERIFY(std::filesystem::exists(newPath));
    }

    void CLoafCoreTest::undoRedoEmptyStackCopyTrashCyclicAndPartialFailure() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path d(tmpDir.path().toStdString());
        const auto                  dataDir = d / "xdg_data";
        std::filesystem::create_directories(dataDir);
        ::setenv("XDG_DATA_HOME", dataDir.c_str(), 1);

        // Empty stack returns error instead of aborting.
        CUndoStack stack;
        QVERIFY(!stack.undo().has_value());
        QVERIFY(!stack.redo().has_value());

        // Cyclic rename undo/redo.
        QVERIFY(writeAtomic(d / "a.txt", std::string_view{"A"}).has_value());
        QVERIFY(writeAtomic(d / "b.txt", std::string_view{"B"}).has_value());
        const std::vector<std::pair<std::filesystem::path, std::filesystem::path>> swap = {{d / "a.txt", d / "b.txt"}, {d / "b.txt", d / "a.txt"}};
        QVERIFY(batchRenamePairs(swap).has_value());
        stack.push(SUndoEntry{"Batch Rename", SUndoRename{swap}});
        QVERIFY(stack.undo().has_value());
        {
            std::ifstream     inA(d / "a.txt", std::ios::binary);
            const std::string sA((std::istreambuf_iterator<char>(inA)), std::istreambuf_iterator<char>());
            QCOMPARE(sA, std::string("A"));
        }
        QVERIFY(stack.redo().has_value());
        {
            std::ifstream     inA(d / "a.txt", std::ios::binary);
            const std::string sA((std::istreambuf_iterator<char>(inA)), std::istreambuf_iterator<char>());
            QCOMPARE(sA, std::string("B"));
        }

        // Copy undo trashes target instead of permanent delete, and redo restores it.
        QVERIFY(writeAtomic(d / "src.txt", std::string_view{"orig"}).has_value());
        QVERIFY(writeAtomic(d / "copy.txt", std::string_view{"edited"}).has_value());
        stack.push(SUndoEntry{"Copy", SUndoCopy{{{d / "src.txt", d / "copy.txt"}}}});
        QVERIFY(stack.undo().has_value());
        QVERIFY(!std::filesystem::exists(d / "copy.txt"));
        const auto onlyHome = CTrashService::homeTrash();
        QVERIFY(!CTrashService::listIn(std::span{&onlyHome, 1}).empty());
        QVERIFY(stack.redo().has_value());
        QVERIFY(std::filesystem::exists(d / "copy.txt"));
        {
            std::ifstream     inC(d / "copy.txt", std::ios::binary);
            const std::string sC((std::istreambuf_iterator<char>(inC)), std::istreambuf_iterator<char>());
            QCOMPARE(sC, std::string("edited"));
        }

        // Partial failure preserves remaining items on undo stack.
        QVERIFY(writeAtomic(d / "moved1.txt", std::string_view{"1"}).has_value());
        stack.push(SUndoEntry{"Move", SUndoMove{{{d / "missing_orig.txt", d / "missing_moved.txt"}, {d / "orig1.txt", d / "moved1.txt"}}}});
        QVERIFY(!stack.undo().has_value());
        QVERIFY(std::filesystem::exists(d / "orig1.txt"));
        QVERIFY(stack.canUndo());
        QVERIFY(stack.canRedo());

        ::unsetenv("XDG_DATA_HOME");
    }

    void CLoafCoreTest::operationTrackerPublishesProgressBusyAndCancellation() {
        COperationTracker tracker;
        QSignalSpy        opsSpy(&tracker, &COperationTracker::operationsJsonChanged);
        QSignalSpy        busySpy(&tracker, &COperationTracker::busyChanged);

        QVERIFY(!tracker.busy());
        QCOMPARE(tracker.operationsJson(), QStringLiteral("[]"));

        std::shared_ptr<std::atomic<bool>> cancelFlag;
        const std::int64_t                 id = tracker.begin(QStringLiteral("Copying…"), cancelFlag);
        QVERIFY(tracker.busy());
        QCOMPARE(busySpy.count(), 1);
        QCOMPARE(opsSpy.count(), 1);
        QVERIFY(cancelFlag != nullptr && !cancelFlag->load());

        const QJsonArray initArr = QJsonDocument::fromJson(tracker.operationsJson().toUtf8()).array();
        QCOMPARE(initArr.size(), 1);
        QCOMPARE(initArr.at(0).toObject().value(QStringLiteral("percent")).toInt(), -1);

        tracker.update(id, 0.5, QStringLiteral("10 MB/s"));
        const QJsonArray arr = QJsonDocument::fromJson(tracker.operationsJson().toUtf8()).array();
        QCOMPARE(arr.size(), 1);
        QCOMPARE(arr.at(0).toObject().value(QStringLiteral("progress")).toDouble(), 0.5);
        QCOMPARE(arr.at(0).toObject().value(QStringLiteral("percent")).toInt(), 50);
        QCOMPARE(arr.at(0).toObject().value(QStringLiteral("speed")).toString(), QStringLiteral("10 MB/s"));

        tracker.cancel(id);
        QVERIFY(cancelFlag->load());

        tracker.end(id);
        QVERIFY(!tracker.busy());
        QCOMPARE(busySpy.count(), 2);
        QCOMPARE(tracker.operationsJson(), QStringLiteral("[]"));
    }

    void CLoafCoreTest::networkControllerMigratesLegacySmbAndRemovesAllProfiles() {
        QTemporaryDir cfgDir;
        QVERIFY(cfgDir.isValid());
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", cfgDir.path().toUtf8());

        const std::filesystem::path loafDir = std::filesystem::path(cfgDir.path().toStdString()) / "loaf";
        std::filesystem::create_directories(loafDir);
        {
            std::ofstream out(loafDir / "config.json", std::ios::binary);
            out << R"({"smbProfiles":"[{\"id\":\"legacy-1\",\"protocol\":\"smb\",\"name\":\"NAS 1\",\"server\":\"nas1.local\",\"share\":\"media\"},{\"id\":\"legacy-2\",\"protocol\":\"smb\",\"name\":\"NAS 2\",\"server\":\"nas2.local\",\"share\":\"docs\"}]"})";
        }

        CNetworkController net;
        QCOMPARE(net.profiles().size(), std::size_t{2});
        QCOMPARE(CSettingsStore::get("smbProfiles"), std::optional<std::string>("[]"));

        net.removeProfile(QStringLiteral("legacy-1"));
        QCOMPARE(net.profiles().size(), std::size_t{1});

        net.removeProfile(QStringLiteral("legacy-2"));
        QCOMPARE(net.profiles().size(), std::size_t{0});
        QCOMPARE(net.networkProfilesJson(), QStringLiteral("[]"));
        QCOMPARE(net.smbProfilesJson(), QStringLiteral("[]"));

        // Reloading after removing all drives must keep the list empty.
        net.loadProfiles();
        QCOMPARE(net.profiles().size(), std::size_t{0});

        // Stale legacy smbProfiles alongside networkProfiles must not resurrect drives when the last drive is removed.
        (void)net.saveProfile(QStringLiteral("p-last"), QStringLiteral("smb"), QStringLiteral("Last"), QStringLiteral("last.local"), QStringLiteral("share"), QString{}, QString{},
                              445, false);
        CSettingsStore::set("smbProfiles", R"([{"id":"stale-1","protocol":"smb","name":"Stale","server":"stale.local","share":"old"}])");
        net.removeProfile(QStringLiteral("p-last"));
        QCOMPARE(net.profiles().size(), std::size_t{0});
        QCOMPARE(net.networkProfilesJson(), QStringLiteral("[]"));
        QCOMPARE(CSettingsStore::get("smbProfiles"), std::optional<std::string>("[]"));

        if (oldXdg.isEmpty())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", oldXdg);
    }

    void CLoafCoreTest::networkControllerSavesUpdatesAndRemovesProfiles() {
        QTemporaryDir cfgDir;
        QVERIFY(cfgDir.isValid());
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", cfgDir.path().toUtf8());

        CNetworkController net;
        QSignalSpy         netSpy(&net, &CNetworkController::networkProfilesJsonChanged);
        QSignalSpy         placesSpy(&net, &CNetworkController::placesRefreshNeeded);

        const QString      id = net.saveProfile(QStringLiteral("p1"), QStringLiteral("smb"), QStringLiteral("NAS"), QStringLiteral("nas.local"), QStringLiteral("media"),
                                                QStringLiteral("alice"), QString{}, 445, false);
        QCOMPARE(id, QStringLiteral("p1"));
        QCOMPARE(net.profiles().size(), std::size_t{1});
        QVERIFY(netSpy.count() >= 1);
        QCOMPARE(placesSpy.count(), 1);
        QVERIFY(net.smbProfilesJson().contains(QStringLiteral("nas.local")));

        (void)net.saveProfile(QStringLiteral("p2"), QStringLiteral("webdav"), QStringLiteral("Cloud"), QStringLiteral("dav.example"), QStringLiteral("files"), QString{}, QString{},
                              443, true);
        QCOMPARE(net.profiles().size(), std::size_t{2});
        QCOMPARE(QJsonDocument::fromJson(net.networkProfilesJson().toUtf8()).array().size(), 2);
        QCOMPARE(QJsonDocument::fromJson(net.smbProfilesJson().toUtf8()).array().size(), 1);

        net.removeProfile(QStringLiteral("p1"));
        QCOMPARE(net.profiles().size(), std::size_t{1});
        QCOMPARE(QJsonDocument::fromJson(net.smbProfilesJson().toUtf8()).array().size(), 0);

        if (oldXdg.isEmpty())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", oldXdg);
    }

    void CLoafCoreTest::placesControllerHidesReordersAndResetsPlaces() {
        QTemporaryDir cfgDir;
        QVERIFY(cfgDir.isValid());
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", cfgDir.path().toUtf8());

        CPlacesController places([]() { return SPlacesContext{QStringLiteral("Workstation"), QStringLiteral("host"), QStringLiteral("desktop"), {}}; });

        const auto        parseIds = [](const QString& json) {
            QStringList ids;
            for (const QJsonValue& v : QJsonDocument::fromJson(json.toUtf8()).array())
                ids.append(v.toObject().value(QStringLiteral("id")).toString());
            return ids;
        };

        const QStringList initial = parseIds(places.allPlacesJson());
        QVERIFY(initial.size() >= 3);
        QCOMPARE(initial.at(0), QStringLiteral("pc"));

        places.movePlace(QStringLiteral("starred"), 0);
        const QStringList reordered = parseIds(places.allPlacesJson());
        QCOMPARE(reordered.at(0), QStringLiteral("starred"));

        places.setPlaceHidden(QStringLiteral("recent"), true);
        bool recentHidden = false;
        for (const QJsonValue& v : QJsonDocument::fromJson(places.allPlacesJson().toUtf8()).array()) {
            const QJsonObject o = v.toObject();
            if (o.value(QStringLiteral("id")).toString() == QLatin1StringView("recent"))
                recentHidden = o.value(QStringLiteral("hidden")).toBool();
        }
        QVERIFY(recentHidden);

        places.resetPlaces();
        const QStringList resetIds = parseIds(places.allPlacesJson());
        QCOMPARE(resetIds.at(0), QStringLiteral("pc"));

        if (oldXdg.isEmpty())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", oldXdg);
    }

    void CLoafCoreTest::placesControllerReportsConnectedNetworkProfiles() {
        QTemporaryDir cfgDir;
        QTemporaryDir rtDir;
        QVERIFY(cfgDir.isValid());
        QVERIFY(rtDir.isValid());
        const QByteArray            oldXdg   = qgetenv("XDG_CONFIG_HOME");
        const QByteArray            oldRt    = qgetenv("XDG_RUNTIME_DIR");
        const std::filesystem::path mountDir = std::filesystem::path(rtDir.path().toStdString()) / "gvfs/smb-share:domain=WORKGROUP,server=win.local,share=public,user=guest";
        std::filesystem::create_directories(mountDir);
        qputenv("XDG_CONFIG_HOME", cfgDir.path().toUtf8());
        qputenv("XDG_RUNTIME_DIR", rtDir.path().toUtf8());

        SNetworkProfile connectedProf;
        connectedProf.id       = "p-conn";
        connectedProf.protocol = ENetworkProtocol::Smb;
        connectedProf.name     = "Win Public";
        connectedProf.server   = "win.local";
        connectedProf.share    = "Public";

        SNetworkProfile offlineProf;
        offlineProf.id       = "p-off";
        offlineProf.protocol = ENetworkProtocol::Smb;
        offlineProf.name     = "Offline NAS";
        offlineProf.server   = "offline.local";
        offlineProf.share    = "Data";

        CPlacesController places([&]() {
            SPlacesContext ctx;
            ctx.pcName     = QStringLiteral("Workstation");
            ctx.hostname   = QStringLiteral("host");
            ctx.deviceType = QStringLiteral("desktop");
            ctx.profiles.push_back(connectedProf);
            ctx.profiles.push_back(offlineProf);
            return ctx;
        });
        QSignalSpy        spy(&places, &CPlacesController::placesJsonChanged);
        places.loadPlaces();
        QVERIFY(spy.wait(3000));

        bool foundConn = false;
        bool foundOff  = false;
        for (const QJsonValue& v : QJsonDocument::fromJson(places.placesJson().toUtf8()).array()) {
            const QJsonObject o = v.toObject();
            if (o.value(QStringLiteral("profile_id")).toString() == QLatin1StringView("p-conn")) {
                foundConn = true;
                QCOMPARE(o.value(QStringLiteral("connected")).toBool(), true);
                QCOMPARE(o.value(QStringLiteral("path")).toString(), QString::fromStdString(mountDir.string()));
                QCOMPARE(o.value(QStringLiteral("server")).toString(), QStringLiteral("win.local"));
                QCOMPARE(o.value(QStringLiteral("share")).toString(), QStringLiteral("Public"));
            } else if (o.value(QStringLiteral("profile_id")).toString() == QLatin1StringView("p-off")) {
                foundOff = true;
                QCOMPARE(o.value(QStringLiteral("connected")).toBool(), false);
                QCOMPARE(o.value(QStringLiteral("path")).toString(), QStringLiteral("smb://offline.local/Data"));
            }
        }
        QVERIFY(foundConn);
        QVERIFY(foundOff);

        if (oldXdg.isEmpty())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", oldXdg);
        if (oldRt.isEmpty())
            qunsetenv("XDG_RUNTIME_DIR");
        else
            qputenv("XDG_RUNTIME_DIR", oldRt);
    }

    void CLoafCoreTest::fileOperationsControllerCreatesRenamesAndChecksConflicts() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const QString             root = tmpDir.path();

        COperationTracker         tracker;
        CFileOperationsController ops(&tracker);
        QVERIFY(!ops.canUndo());

        QCOMPARE(ops.createFolder(root, QStringLiteral("sub")), QString{});
        QVERIFY(ops.canUndo());
        QVERIFY(!ops.createFolder(root, QStringLiteral("sub")).isEmpty());

        QCOMPARE(ops.createFile(root, QStringLiteral("note.txt")), QString{});
        const QString filePath = root + QStringLiteral("/note.txt");
        QCOMPARE(ops.renameItem(filePath, QStringLiteral("renamed.txt")), QString{});
        QVERIFY(std::filesystem::exists(std::filesystem::path((root + QStringLiteral("/renamed.txt")).toStdString())));

        QCOMPARE(ops.createFile(root + QStringLiteral("/sub"), QStringLiteral("renamed.txt")), QString{});
        const QString    pathsJson = QString::fromUtf8(QJsonDocument(QJsonArray{root + QStringLiteral("/renamed.txt")}).toJson(QJsonDocument::Compact));
        const QJsonArray conflicts = QJsonDocument::fromJson(ops.checkConflicts(pathsJson, root + QStringLiteral("/sub")).toUtf8()).array();
        QCOMPARE(conflicts.size(), 1);
        QCOMPARE(conflicts.at(0).toObject().value(QStringLiteral("name")).toString(), QStringLiteral("renamed.txt"));
    }

    void CLoafCoreTest::fileOperationsControllerFormatsReadOnlyPermissionErrors() {
        if (::geteuid() == 0)
            QSKIP("Root bypasses POSIX directory write permission checks");

        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path roDir = std::filesystem::path(tmpDir.path().toStdString()) / "readonly";
        std::filesystem::create_directories(roDir);
        QVERIFY(writeAtomic(roDir / "existing.txt", std::string_view{"data"}).has_value());
        QCOMPARE(::chmod(roDir.c_str(), 0555), 0);

        COperationTracker         tracker;
        CFileOperationsController ops(&tracker);
        const QString             roPath = QString::fromStdString(roDir.string());

        const auto                keyOf = [](const QString& json) { return QJsonDocument::fromJson(json.toUtf8()).object().value(QStringLiteral("key")).toString(); };

        QCOMPARE(keyOf(ops.createFolder(roPath, QStringLiteral("blocked"))), QStringLiteral("notify.write-forbidden"));
        QCOMPARE(keyOf(ops.createFile(roPath, QStringLiteral("blocked.txt"))), QStringLiteral("notify.write-forbidden"));
        QCOMPARE(keyOf(ops.createSymlink(QStringLiteral("/tmp"), roPath + QStringLiteral("/link"))), QStringLiteral("notify.write-forbidden"));
        QCOMPARE(keyOf(ops.renameItem(roPath + QStringLiteral("/existing.txt"), QStringLiteral("moved.txt"))), QStringLiteral("notify.write-forbidden"));

        QCOMPARE(::chmod(roDir.c_str(), 0755), 0);
    }

    void CLoafCoreTest::fileOperationsControllerDirSizeReportsItemsCount() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const std::filesystem::path root(tmpDir.path().toStdString());
        QVERIFY(writeAtomic(root / "a.txt", std::string_view{"hello"}).has_value());
        QVERIFY(writeAtomic(root / "b.txt", std::string_view{"world!"}).has_value());

        CFileInspectionController inspect;
        QSignalSpy                spy(&inspect, &CFileInspectionController::dirSizeReady);
        const QString             pathsJson = QString::fromUtf8(QJsonDocument(QJsonArray{tmpDir.path()}).toJson(QJsonDocument::Compact));
        inspect.startDirSize(QStringLiteral("props:test"), pathsJson);
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("props:test"));

        const QJsonObject payload = QJsonDocument::fromJson(spy.at(0).at(1).toString().toUtf8()).object();
        QVERIFY(payload.value(QStringLiteral("items")).isDouble());
        QCOMPARE(payload.value(QStringLiteral("items")).toInteger(), 3);
        QCOMPARE(payload.value(QStringLiteral("bytes")).toInteger(), 11);
        QVERIFY(!payload.value(QStringLiteral("text")).toString().isEmpty());
    }

} // namespace loaf

QTEST_GUILESS_MAIN(loaf::CLoafCoreTest)
#include "TestLoafCore.moc"
