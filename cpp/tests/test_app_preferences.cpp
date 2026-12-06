#include "../src/core/settings_store.hpp"
#include "../src/ui/sidebar_preferences.hpp"

#include "qtemporarydir.h"
#include "qtest.h"

namespace loaf {

    class CAppPreferencesTest : public QObject {
        Q_OBJECT

      private Q_SLOTS:
        void sidebarPreferencesCrudAndPersistence();
    };

    void CAppPreferencesTest::sidebarPreferencesCrudAndPersistence() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        qputenv("XDG_CONFIG_HOME", tempDir.path().toUtf8());

        CSidebarPreferences prefs;
        prefs.load();
        QVERIFY(prefs.loaded());
        QCOMPARE(prefs.showInternalDrives(), true);
        QCOMPARE(prefs.sidebarTab(), QStringLiteral("all"));

        prefs.setShowInternalDrives(false);
        prefs.setDriveHidden(QStringLiteral("/dev/sda1"), true);
        QVERIFY(prefs.isDriveHidden(QStringLiteral("/dev/sda1")));
        prefs.setDriveHidden(QStringLiteral("/dev/sda1"), false);
        QVERIFY(!prefs.isDriveHidden(QStringLiteral("/dev/sda1")));
        prefs.setDriveHidden(QStringLiteral("/dev/sdb1"), true);

        prefs.toggleSectionCollapsed(QStringLiteral("drives"));
        QVERIFY(prefs.isSectionCollapsed(QStringLiteral("drives")));
        prefs.setSectionCollapsed(QStringLiteral("drives"), false);
        QVERIFY(!prefs.isSectionCollapsed(QStringLiteral("drives")));
        prefs.setSectionCollapsed(QStringLiteral("network"), true);

        const QString tabId = prefs.addCustomTab(QStringLiteral("  Work  "), QStringLiteral("briefcase"));
        QVERIFY(tabId.startsWith(QStringLiteral("tab_")));
        QCOMPARE(prefs.customTabs().size(), 1);
        prefs.renameCustomTab(tabId, QStringLiteral("Projects"));
        prefs.addCustomTabItem(tabId, QVariantMap{{QStringLiteral("path"), QStringLiteral("/home/user/code")}});
        prefs.addCustomTabItem(tabId, QVariantMap{{QStringLiteral("path"), QStringLiteral("/home/user/code")}});
        QCOMPARE(prefs.customTabs().first().toMap().value(QStringLiteral("items")).toList().size(), 1);
        QCOMPARE(prefs.customTabs().first().toMap().value(QStringLiteral("items")).toList().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("code"));

        CSidebarPreferences reloaded;
        reloaded.load();
        QCOMPARE(reloaded.showInternalDrives(), false);
        QVERIFY(reloaded.isDriveHidden(QStringLiteral("/dev/sdb1")));
        QVERIFY(reloaded.isSectionCollapsed(QStringLiteral("network")));
        QCOMPARE(reloaded.customTabs().size(), 1);
        QCOMPARE(reloaded.customTabs().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Projects"));

        reloaded.removeCustomTabItem(tabId, QStringLiteral("/home/user/code"));
        QVERIFY(reloaded.customTabs().first().toMap().value(QStringLiteral("items")).toList().isEmpty());
        reloaded.removeCustomTab(tabId);
        QVERIFY(reloaded.customTabs().isEmpty());
    }

} // namespace loaf

QTEST_MAIN(loaf::CAppPreferencesTest)
#include "test_app_preferences.moc"
