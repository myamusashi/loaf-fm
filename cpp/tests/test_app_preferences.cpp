#include "../src/core/settings_store.hpp"
#include "../src/ui/app_preferences.hpp"
#include "../src/ui/sidebar_preferences.hpp"

#include "qtemporarydir.h"
#include "qtest.h"

namespace loaf {

    class CAppPreferencesTest : public QObject {
        Q_OBJECT

      private Q_SLOTS:
        void initTestCase();
        void sidebarPreferencesCrudAndPersistence();
        void appPreferencesRoundTripPersistence();
        void appPreferencesClampingValidationAndMigrations();

      private:
        QTemporaryDir mConfigDir;
    };

    void CAppPreferencesTest::initTestCase() {
        QVERIFY(mConfigDir.isValid());
        qputenv("XDG_CONFIG_HOME", mConfigDir.path().toUtf8());
    }

    void CAppPreferencesTest::sidebarPreferencesCrudAndPersistence() {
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

    void CAppPreferencesTest::appPreferencesClampingValidationAndMigrations() {
        CSettingsStore::set("backgroundOpacity", "2.5");
        CSettingsStore::set("panelOpacity", "-0.4");
        CSettingsStore::set("outlineIntensity", "999");
        CSettingsStore::set("cornerRadius", "48");
        CSettingsStore::set("fontWeight", "50");
        CSettingsStore::set("scrollStrength", "0");
        CSettingsStore::set("shareProvider", "lan");
        CSettingsStore::set("showNewTabButton", "");
        CSettingsStore::set("showNewWindowButton", "");
        CSettingsStore::set("showNewTabWindowButtons", "false");
        CSettingsStore::set("thumbnailShape", "invalid");
        CSettingsStore::set("density", "bogus");
        CSettingsStore::set("iconColorMode", "invalid");
        CSettingsStore::set("iconColor", "invalid");
        CSettingsStore::set("archiveOpenAction", "invalid");
        CSettingsStore::set("smbAutoDiscovery", "false");
        CSettingsStore::set("disabledMenuItems", "{\"copy\":true}");

        CAppPreferences prefs;
        prefs.load();
        QVERIFY(prefs.loaded());
        QCOMPARE(prefs.backgroundOpacity(), 1.0);
        QCOMPARE(prefs.panelOpacity(), 0.0);
        QCOMPARE(prefs.outlineIntensity(), 100);
        QCOMPARE(prefs.cornerRadius(), 24);
        QCOMPARE(prefs.fontWeight(), 200);
        QCOMPARE(prefs.scrollStrength(), 1);
        QCOMPARE(prefs.shareProvider(), QStringLiteral("local"));
        QCOMPARE(prefs.showNewTabButton(), false);
        QCOMPARE(prefs.showNewWindowButton(), false);
        QCOMPARE(prefs.thumbnailShape(), QStringLiteral("square"));
        QCOMPARE(prefs.density(), QStringLiteral("comfortable"));
        QCOMPARE(prefs.iconColorMode(), QStringLiteral("folders"));
        QCOMPARE(prefs.iconColor(), QStringLiteral("primary"));
        QCOMPARE(prefs.archiveOpenAction(), QStringLiteral("browse"));
        QCOMPARE(prefs.smbAutoDiscovery(), false);
        QCOMPARE(prefs.disabledMenuItems().value(QStringLiteral("copy")).toBool(), true);
    }

    void CAppPreferencesTest::appPreferencesRoundTripPersistence() {
        CAppPreferences prefs;
        // Writes before load() must be ignored.
        prefs.setThemeMode(QStringLiteral("dark"));
        QVERIFY(!CSettingsStore::get("themeMode").has_value());

        prefs.load();
        prefs.setThemeMode(QStringLiteral("dark"));
        prefs.setAccentName(QStringLiteral("nord"));
        prefs.setCornerRadius(16);
        prefs.setFontWeight(600);
        prefs.setScrollStrength(75);
        prefs.setShowNewTabButton(false);
        prefs.setShowNewWindowButton(true);
        prefs.setDisabledMenuItems(QVariantMap{{QStringLiteral("delete"), true}});

        CAppPreferences reloaded;
        reloaded.load();
        QCOMPARE(reloaded.themeMode(), QStringLiteral("dark"));
        QCOMPARE(reloaded.accentName(), QStringLiteral("nord"));
        QCOMPARE(reloaded.cornerRadius(), 16);
        QCOMPARE(reloaded.fontWeight(), 600);
        QCOMPARE(reloaded.scrollStrength(), 75);
        QCOMPARE(reloaded.showNewTabButton(), false);
        QCOMPARE(reloaded.showNewWindowButton(), true);
        QCOMPARE(reloaded.disabledMenuItems().value(QStringLiteral("delete")).toBool(), true);
    }

} // namespace loaf

QTEST_MAIN(loaf::CAppPreferencesTest)
#include "test_app_preferences.moc"
