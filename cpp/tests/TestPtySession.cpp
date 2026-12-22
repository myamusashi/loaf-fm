#include "terminal/PtySession.hpp"

#include "qcoreapplication.h"
#include "qdir.h"
#include "qelapsedtimer.h"
#include "qsignalspy.h"
#include "qtemporarydir.h"
#include "qtest.h"

using namespace loaf::terminal;

class CPtySessionTest : public QObject {
    Q_OBJECT

  private Q_SLOTS:
    void spawnIoResizeAndExit() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        CPtySession pty;
        QByteArray  received;
        connect(&pty, &CPtySession::dataReceived, this, [&received](const QByteArray& chunk) { received.append(chunk); });
        QSignalSpy exitSpy(&pty, &CPtySession::exited);

        QVERIFY(pty.start(tempDir.path(), 80, 24, 640, 384, QStringLiteral("/bin/sh"), false));
        QVERIFY(pty.isRunning());
        QVERIFY(pty.childPid() > 0);

        const QByteArray expectedPath = tempDir.path().toUtf8();
        pty.write("pwd\n");
        QTRY_VERIFY_WITH_TIMEOUT(received.contains(expectedPath), 3000);

        pty.resize(100, 30, 800, 480);
        received.clear();
        pty.write("stty size\n");
        QTRY_VERIFY_WITH_TIMEOUT(received.contains("30 100"), 3000);

        // Idle shell should own foreground pgrp.
        QTRY_VERIFY_WITH_TIMEOUT(pty.isShellIdleForeground(), 2000);

        pty.write("exit 0\n");
        QTRY_COMPARE_WITH_TIMEOUT(exitSpy.count(), 1, 3000);
        QCOMPARE(exitSpy.at(0).at(0).toInt(), 0);
        QVERIFY(!pty.isRunning());
    }

    void shellIntegrationDirExists() {
        const QString dir = CPtySession::shellIntegrationDir();
        QVERIFY(!dir.isEmpty());
        QVERIFY(QDir(dir).exists(QStringLiteral("bash/loaf.bash")));
        QVERIFY(QDir(dir).exists(QStringLiteral("zsh/.zshrc")));
        QVERIFY(QDir(dir).exists(QStringLiteral("fish/vendor_conf.d/loaf.fish")));
    }

    void resolvesPasswdShellOverNixStdenvBash() {
        const QString shPath   = QStringLiteral("/bin/sh");
        const QString nixBash  = QStringLiteral("/nix/store/1cyiaq51190ixf0i9zs3rk4wqrfcxsvl-bash-5.3p20/bin/bash");
        const QString resolved = CPtySession::resolveDefaultShell(nixBash, shPath);
        QCOMPARE(resolved, shPath);
    }
};

QTEST_MAIN(CPtySessionTest)
#include "TestPtySession.moc"
