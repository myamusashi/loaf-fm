#include "terminal/TerminalController.hpp"
#include "terminal/TerminalSync.hpp"

#include "qdir.h"
#include "qfileinfo.h"
#include "qsignalspy.h"
#include "qstandardpaths.h"
#include "qtemporarydir.h"
#include "qtest.h"

using namespace loaf::terminal;

class CTerminalSyncTest : public QObject {
    Q_OBJECT

  private Q_SLOTS:
    void escapesSpecialCharactersSafely() {
        const auto cmd = CTerminalSync::buildShellCdCommand(QStringLiteral("/tmp/it's a $dir/sub"));
        QVERIFY(cmd.has_value());
        QCOMPARE(*cmd, QByteArray(" cd -- '/tmp/it'\\''s a $dir/sub'\n"));

        const auto nuCmd = CTerminalSync::buildShellCdCommand(QStringLiteral("/tmp/it's a \"quoted\" $dir\\sub"), EShellSyntax::Nushell);
        QVERIFY(nuCmd.has_value());
        QCOMPARE(*nuCmd, QByteArray(" cd -- \"/tmp/it's a \\\"quoted\\\" $dir\\\\sub\"\n"));

        // Reject newline/CR injection.
        QVERIFY(!CTerminalSync::buildShellCdCommand(QStringLiteral("/tmp/bad\nrm -rf /")).has_value());
        QVERIFY(!CTerminalSync::buildShellCdCommand(QStringLiteral("/tmp/bad\rid")).has_value());
        QVERIFY(!CTerminalSync::buildShellCdCommand(QStringLiteral("relative/path")).has_value());
        QVERIFY(!CTerminalSync::buildShellCdCommand(QStringLiteral("/tmp/bad\nrm"), EShellSyntax::Nushell).has_value());
    }

    void loafToTerminalAndBusyDeferral() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString subA = root.path() + QStringLiteral("/dir a");
        const QString subB = root.path() + QStringLiteral("/dir 'b'");
        QVERIFY(QDir().mkpath(subA));
        QVERIFY(QDir().mkpath(subB));

        CTerminalSync sync;
        sync.setInitialDirectory(root.path());

        // Idle shell -> immediate cd command.
        const auto cmd1 = sync.onLoafLocationChanged(subA, QStringLiteral("dir"), true, EPromptState::Input, 1000);
        QVERIFY(cmd1.has_value());
        QVERIFY(cmd1->startsWith(" cd -- '"));
        QCOMPARE(sync.syncState(), ESyncState::Synced);

        // Echo back from OSC 7 within suppression window must NOT bounce back to Loaf.
        const auto navEcho = sync.onTerminalPwdChanged(subA, 1200);
        QVERIFY(!navEcho.has_value());

        // Busy shell (running vim/sleep) -> must defer and NOT inject cd!
        const auto cmdBusy = sync.onLoafLocationChanged(subB, QStringLiteral("dir"), false, EPromptState::Running, 2000);
        QVERIFY(!cmdBusy.has_value());
        QCOMPARE(sync.syncState(), ESyncState::Deferred);
        QCOMPARE(sync.pendingDirectory(), QDir::cleanPath(subB));

        // When shell returns to idle prompt -> deferred directory flushes automatically.
        const auto cmdFlush = sync.onPromptBecameIdle(true, EPromptState::Prompt, 3000);
        QVERIFY(cmdFlush.has_value());
        QVERIFY(cmdFlush->contains("dir '\\''b'\\''"));
        QCOMPARE(sync.syncState(), ESyncState::Synced);
    }

    void twoWayTerminalToLoafAndVirtualViews() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString sub = root.path() + QStringLiteral("/child");
        QVERIFY(QDir().mkpath(sub));

        CTerminalSync sync;
        sync.setInitialDirectory(root.path());

        // User runs cd child inside terminal -> Loaf navigates in TwoWay mode.
        const auto nav = sync.onTerminalPwdChanged(sub, 5000);
        QVERIFY(nav.has_value());
        QCOMPARE(*nav, QDir::cleanPath(sub));

        // Switching to LoafToTerminal mode suppresses terminal -> Loaf navigation.
        sync.setSyncMode(ESyncMode::LoafToTerminal);
        QVERIFY(!sync.onTerminalPwdChanged(root.path(), 6000).has_value());

        // Virtual view (Trash) must not emit cd.
        QVERIFY(!sync.onLoafLocationChanged(QStringLiteral("/tmp"), QStringLiteral("trash"), true, EPromptState::Input, 7000).has_value());
        QCOMPARE(sync.syncState(), ESyncState::VirtualLocation);
    }

    void liveBashTwoWayDirectorySync() {
        const QString bashPath = QStandardPaths::findExecutable(QStringLiteral("bash"));
        if (bashPath.isEmpty())
            QSKIP("bash not available");

        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString dirA = QDir::cleanPath(root.path() + QStringLiteral("/folder alpha"));
        const QString dirB = QDir::cleanPath(root.path() + QStringLiteral("/folder 'beta'"));
        QVERIFY(QDir().mkpath(dirA));
        QVERIFY(QDir().mkpath(dirB));

        CTerminalController ctrl;
        QSignalSpy          navSpy(&ctrl, &CTerminalController::navigateLoafRequested);

        QVERIFY(ctrl.start(dirA, QStringLiteral("dir"), bashPath));
        QTRY_COMPARE_WITH_TIMEOUT(ctrl.cwd(), dirA, 4000);

        // Wait until bash integration emits OSC 133 prompt ready.
        QTRY_VERIFY_WITH_TIMEOUT(ctrl.terminal()->promptState() == EPromptState::Prompt || ctrl.terminal()->promptState() == EPromptState::Input, 4000);

        // Loaf -> Terminal auto-cd (with space and single quotes in folder name).
        ctrl.setLoafLocation(dirB, QStringLiteral("dir"));
        QTRY_COMPARE_WITH_TIMEOUT(ctrl.cwd(), dirB, 4000);
        // Echo suppression must prevent bouncing back to Loaf.
        QCOMPARE(navSpy.count(), 0);

        // Terminal -> Loaf two-way sync via OSC 7.
        ctrl.sendInputBytes(QStringLiteral("cd '%1'\n").arg(dirA).toUtf8(), true);
        QTRY_COMPARE_WITH_TIMEOUT(navSpy.count(), 1, 4000);
        QCOMPARE(navSpy.at(0).at(0).toString(), dirA);

        ctrl.stop();
    }

    void liveNushellTwoWayDirectorySync() {
        QString nuPath = QStandardPaths::findExecutable(QStringLiteral("nu"));
        if (nuPath.isEmpty() && QFileInfo(QStringLiteral("/run/current-system/sw/bin/nu")).isExecutable())
            nuPath = QStringLiteral("/run/current-system/sw/bin/nu");
        if (nuPath.isEmpty())
            QSKIP("nu not available on PATH");

        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString dirA = QDir::cleanPath(root.path() + QStringLiteral("/nu alpha"));
        const QString dirB = QDir::cleanPath(root.path() + QStringLiteral("/nu 'beta'"));
        QVERIFY(QDir().mkpath(dirA));
        QVERIFY(QDir().mkpath(dirB));

        CTerminalController ctrl;
        QSignalSpy          navSpy(&ctrl, &CTerminalController::navigateLoafRequested);

        QVERIFY(ctrl.start(dirA, QStringLiteral("dir"), nuPath));
        QTRY_COMPARE_WITH_TIMEOUT(ctrl.cwd(), dirA, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(ctrl.terminal()->promptState() == EPromptState::Prompt || ctrl.terminal()->promptState() == EPromptState::Input, 5000);

        // Loaf -> Nushell auto-cd (double-quoted escaping with spaces and single quotes).
        ctrl.setLoafLocation(dirB, QStringLiteral("dir"));
        QTRY_COMPARE_WITH_TIMEOUT(ctrl.cwd(), dirB, 5000);
        QCOMPARE(navSpy.count(), 0);

        // Nushell -> Loaf two-way sync via built-in OSC 7.
        ctrl.sendInputBytes(QStringLiteral("cd \"%1\"\n").arg(dirA).toUtf8(), true);
        QTRY_COMPARE_WITH_TIMEOUT(navSpy.count(), 1, 5000);
        QCOMPARE(navSpy.at(0).at(0).toString(), dirA);

        ctrl.stop();
    }
};

QTEST_MAIN(CTerminalSyncTest)
#include "TestTerminalSync.moc"
