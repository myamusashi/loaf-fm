#include "../src/desktop/NativeBridge.hpp"
#include "../src/ui/BatchRenameModel.hpp"
#include "../src/ui/ContextMenuController.hpp"
#include "../src/ui/KeymapRegistry.hpp"
#include "../src/ui/ListColumnsController.hpp"
#include "../src/ui/LoafFormat.hpp"
#include "../src/ui/PcDashboardController.hpp"
#include "../src/ui/PropertiesController.hpp"
#include "../src/ui/SessionController.hpp"
#include "../src/ui/sidebar/Model.hpp"
#include "../src/ui/ThemePalette.hpp"

#include "qsignalspy.h"

#include "qfont.h"
#include "qfontmetrics.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qtemporarydir.h"
#include "qtest.h"
#include "qtextlayout.h"

namespace loaf {

    class CUiModelsTest : public QObject {
        Q_OBJECT

      private Q_SLOTS:
        void initTestCase() {
            QVERIFY(mTempConfig.isValid());
            qputenv("XDG_CONFIG_HOME", mTempConfig.path().toUtf8());
        }

        void loafFormatBasics() {
            auto* fmt = CLoafFormat::instance();
            QCOMPARE(fmt->formatBytes(0), QStringLiteral("0 B"));
            QCOMPARE(fmt->formatBytes(2048), QStringLiteral("2 KB"));
            QVERIFY(fmt->formatBytes(5.0 * 1024.0 * 1024.0).contains(QStringLiteral("MB")));
            QCOMPARE(fmt->plural(1, QStringLiteral("1 item"), QStringLiteral("%1 items")), QStringLiteral("1 item"));
            QCOMPARE(fmt->plural(3, QStringLiteral("1 item"), QStringLiteral("%1 items")), QStringLiteral("3 items"));
            QCOMPARE(fmt->substitute(QStringLiteral("Hello %1 (%2)"), QVariantList{QStringLiteral("Loaf"), 42}), QStringLiteral("Hello Loaf (42)"));
            QCOMPARE(fmt->absoluteTime(0), QStringLiteral("-"));
            QVERIFY(fmt->absoluteTime(1700000000).contains(QStringLiteral("  ")));
        }

        void propertiesControllerStateAndHelpers() {
            CPropertiesController ctrl;
            ctrl.applyInfoMap(QVariantMap{
                {QStringLiteral("mode_bits"), 04755},
                {QStringLiteral("is_owner"), true},
                {QStringLiteral("size_str"), QStringLiteral("4.2 MB (4,404,019 bytes)")},
                {QStringLiteral("device"), QStringLiteral("/dev/nvme0n1p2")},
                {QStringLiteral("custom_icon_spec"), QStringLiteral("{\"kind\":\"glyph\",\"name\":\"star\"}")},
            });
            QCOMPARE(ctrl.mode(), 0755);
            QCOMPARE(ctrl.octalModeText(), QStringLiteral("755"));
            QVERIFY(!ctrl.permissionsDirty());
            QCOMPARE(ctrl.effectiveModeForApply(), 04755);
            QCOMPARE(ctrl.shortFileSize(), QStringLiteral("4.2 MB"));
            QCOMPARE(ctrl.deviceShortName(), QStringLiteral("nvme0n1p2"));
            QVERIFY(ctrl.hasIconSpec());
            QCOMPARE(ctrl.iconSpec().value(QStringLiteral("name")).toString(), QStringLiteral("star"));

            ctrl.togglePermissionBit(0001);
            QCOMPARE(ctrl.mode(), 0754);
            QCOMPARE(ctrl.octalModeText(), QStringLiteral("754"));
            QVERIFY(ctrl.permissionsDirty());
            QCOMPARE(ctrl.effectiveModeForApply(), 04754);

            ctrl.applyDirSizeText(QStringLiteral("12.5 GB (12,345 bytes), 400 items"));
            QCOMPARE(ctrl.shortDirSize(), QStringLiteral("12.5 GB"));

            ctrl.applyDetailsJson(QStringLiteral("[{\"category\":\"Image\",\"label\":\"Width\",\"value\":\"1920\"},"
                                                 "{\"category\":\"Camera\",\"label\":\"Model\",\"value\":\"X100V\"},"
                                                 "{\"category\":\"Image\",\"label\":\"Height\",\"value\":\"1080\"}]"));
            QCOMPARE(ctrl.detailGroups().size(), 2);
            QCOMPARE(ctrl.detailGroups().at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Image"));
            QCOMPARE(ctrl.detailGroups().at(0).toMap().value(QStringLiteral("rows")).toList().size(), 2);

            ctrl.applyChecksums(QStringLiteral("d41d8cd98f00b204e9800998ecf8427e"), QStringLiteral("e3b0c442"), QString());
            QVERIFY(!ctrl.checksumMatches());
            ctrl.setCompareHash(QStringLiteral("  D41D8CD98F00B204E9800998ECF8427E \n"));
            QVERIFY(ctrl.checksumMatches());
            ctrl.setCompareHash(QStringLiteral("deadbeef"));
            QVERIFY(!ctrl.checksumMatches());
        }

        void pcDashboardControllerNormalizationAndAggregation() {
            CPcDashboardController ctrl;
            ctrl.applyCustomizationJson(QStringLiteral("[\"external\",\"unknown\",\"places\",\"places\"]"),
                                        QStringLiteral("{\"places\":{\"visible\":false,\"view\":\"carousel\"},\"frequent\":{\"view\":\"invalid\"}}"));
            QCOMPARE(ctrl.sectionOrder(),
                     (QStringList{QStringLiteral("external"), QStringLiteral("places"), QStringLiteral("frequent"), QStringLiteral("internal"), QStringLiteral("remotes"),
                                  QStringLiteral("network")}));
            QVERIFY(!ctrl.isSectionVisible(QStringLiteral("places")));
            QCOMPARE(ctrl.sectionView(QStringLiteral("places")), QStringLiteral("carousel"));
            QCOMPARE(ctrl.sectionView(QStringLiteral("frequent")), QStringLiteral("carousel"));

            ctrl.reorderSection(0, 1);
            QCOMPARE(ctrl.sectionOrder().at(0), QStringLiteral("places"));
            QCOMPARE(ctrl.sectionOrder().at(1), QStringLiteral("external"));
            ctrl.toggleSectionVisibility(QStringLiteral("places"));
            QVERIFY(ctrl.isSectionVisible(QStringLiteral("places")));
            ctrl.setSectionView(QStringLiteral("places"), QStringLiteral("grid"));
            QCOMPARE(ctrl.sectionView(QStringLiteral("places")), QStringLiteral("grid"));

            ctrl.updateDrivesJson(QStringLiteral("[{\"device\":\"/dev/nvme0n1p2\",\"is_external\":false,\"total_bytes\":1000,\"used_bytes\":250},"
                                                 "{\"device\":\"/dev/nvme0n1p3\",\"is_external\":false,\"total_bytes\":3000,\"used_bytes\":750},"
                                                 "{\"device\":\"/dev/sdb1\",\"is_external\":true,\"total_bytes\":500,\"used_bytes\":100}]"));
            QCOMPARE(ctrl.internalDrives().size(), 2);
            QCOMPARE(ctrl.externalDrives().size(), 1);
            QCOMPARE(ctrl.totalInternalBytes(), 4000.0);
            QCOMPARE(ctrl.usedInternalBytes(), 1000.0);
            QCOMPARE(ctrl.freeInternalBytes(), 3000.0);
            QCOMPARE(ctrl.overallUsage(), 0.25);

            ctrl.updateDiscoveredServersJson(QStringLiteral("[{\"server\":\"nas\",\"name\":\"NAS\",\"address\":\"192.168.1.5\",\"ignored\":false},"
                                                            "{\"server\":\"old\",\"name\":\"Old\",\"ignored\":true}]"));
            QCOMPARE(ctrl.discoveredServers().size(), 1);
            QCOMPARE(ctrl.serverSubtitle(ctrl.discoveredServers().at(0).toMap()), QStringLiteral("nas  \u00b7  192.168.1.5"));

            ctrl.updateNetworkAndPlacesJson(QStringLiteral("[{\"id\":\"p1\",\"protocol\":\"smb\",\"server\":\"nas\",\"connected\":true},"
                                                           "{\"id\":\"p2\",\"protocol\":\"webdav\",\"server\":\"dav\",\"connected\":false}]"),
                                            QStringLiteral("[{\"id\":\"home\",\"kind\":\"place\",\"name\":\"Home\"},"
                                                           "{\"id\":\"b1\",\"kind\":\"network\",\"name\":\"FTP\",\"path\":\"ftp://host\"},"
                                                           "{\"id\":\"b2\",\"kind\":\"network\",\"profile_id\":\"p1\",\"name\":\"Dup\"}]"));
            QCOMPARE(ctrl.quickPlaces().size(), 1);
            QCOMPARE(ctrl.remoteItems().size(), 3);
            QCOMPARE(ctrl.connectedRemotes(), 1);
        }

        void loafFormatQuickLookHtml() {
            auto*             fmt = CLoafFormat::instance();
            const QVariantMap colors{
                {QStringLiteral("keyword"), QStringLiteral("#ff0000")}, {QStringLiteral("string"), QStringLiteral("#00ff00")},
                {QStringLiteral("number"), QStringLiteral("#0000ff")},  {QStringLiteral("comment"), QStringLiteral("#888888")},
                {QStringLiteral("muted"), QStringLiteral("#888888")},   {QStringLiteral("primary"), QStringLiteral("#aa00aa")},
            };
            const QString codeHtml = fmt->formatQuickLookHtml(QStringLiteral("int x = 42; // hi\n"), QStringLiteral("text"), QStringLiteral("cpp"), false, colors);
            QVERIFY(codeHtml.contains(QStringLiteral("42")));
            QVERIFY(codeHtml.contains(QStringLiteral("#ff0000")));

            const QString mdHtml =
                fmt->formatQuickLookHtml(QStringLiteral("# Heading\n\nSome **bold** and `code`."), QStringLiteral("text"), QStringLiteral("markdown"), false, colors);
            QVERIFY(mdHtml.contains(QStringLiteral("Heading")));
            QVERIFY(mdHtml.contains(QStringLiteral("<b>bold</b>")));

            const QString      richMd    = QStringLiteral("---\ntitle: Spec\npublished: true\ncreated: 2026-12-12\ntags: [qt, cpp]\n---\n"
                                                                  "%%secret%%\n"
                                                                  "> [!warning] Watch out\n> Details\n\n"
                                                                  "| Col |\n| --- |\n| Val |\n\n"
                                                                  "- [x] Done\n"
                                                                  "See [[OtherNote#top|Other]].\n");
            const QVariantMap  formatted = fmt->formatQuickLook(richMd, QStringLiteral("text"), QStringLiteral("markdown"), false, colors);
            const QVariantList props     = formatted.value(QStringLiteral("properties")).toList();
            QCOMPARE(props.size(), 4);
            QCOMPARE(props.at(1).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("checkbox"));
            QCOMPARE(props.at(2).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("date"));
            QCOMPARE(props.at(3).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("list"));
            const QString richHtml = formatted.value(QStringLiteral("html")).toString();
            QVERIFY(!richHtml.contains(QStringLiteral("secret")));
            QVERIFY(richHtml.contains(QStringLiteral("Watch out")));
            QVERIFY(richHtml.contains(QStringLiteral("obsidian://OtherNote")));
            QVERIFY(richHtml.contains(QStringLiteral("☑")));

            const QString diffHtml = fmt->formatQuickLookHtml(QStringLiteral("@@ -1 +1 @@\n-old\n+new\n"), QStringLiteral("text"), QStringLiteral("diff"), false, colors);
            QVERIFY(diffHtml.contains(QStringLiteral("@@ -1 +1 @@")));
            QVERIFY(diffHtml.contains(QStringLiteral("#00ff00")));
        }

        void themePaletteAllPresets() {
            auto*             pal          = CThemePalette::instance();
            const QStringList expectedKeys = {
                QStringLiteral("darkBg"),
                QStringLiteral("darkContainer"),
                QStringLiteral("darkContainerFg"),
                QStringLiteral("darkFg"),
                QStringLiteral("darkOutline"),
                QStringLiteral("darkOutlineVariant"),
                QStringLiteral("darkPrimary"),
                QStringLiteral("darkSecondaryContainer"),
                QStringLiteral("darkSecondaryContainerFg"),
                QStringLiteral("darkSurface"),
                QStringLiteral("darkSurfaceHigh"),
                QStringLiteral("darkSurfaceHighest"),
                QStringLiteral("darkSurfaceLow"),
                QStringLiteral("darkSurfaceLowest"),
                QStringLiteral("darkTertiaryContainer"),
                QStringLiteral("darkTextMain"),
                QStringLiteral("darkTextMuted"),
                QStringLiteral("lightBg"),
                QStringLiteral("lightContainer"),
                QStringLiteral("lightContainerFg"),
                QStringLiteral("lightFg"),
                QStringLiteral("lightOutline"),
                QStringLiteral("lightOutlineVariant"),
                QStringLiteral("lightPrimary"),
                QStringLiteral("lightSecondaryContainer"),
                QStringLiteral("lightSecondaryContainerFg"),
                QStringLiteral("lightSurface"),
                QStringLiteral("lightSurfaceHigh"),
                QStringLiteral("lightSurfaceHighest"),
                QStringLiteral("lightSurfaceLow"),
                QStringLiteral("lightSurfaceLowest"),
                QStringLiteral("lightTertiaryContainer"),
                QStringLiteral("lightTextMain"),
                QStringLiteral("lightTextMuted"),
            };
            QCOMPARE(expectedKeys.size(), 34);
            for (const QString& name : {QStringLiteral("lavender"), QStringLiteral("amber"), QStringLiteral("catppuccin"), QStringLiteral("nord"), QStringLiteral("tokyonight"),
                                        QStringLiteral("gruvbox"), QStringLiteral("rosepine")}) {
                const QVariantMap p = pal->paletteFor(name, QStringLiteral("{}"));
                QCOMPARE(p.keys(), expectedKeys);
                for (const QString& key : expectedKeys)
                    QVERIFY2(p.value(key).toString().startsWith(QLatin1Char('#')), qPrintable(name + QLatin1Char('.') + key));
            }
            const QVariantMap wp = pal->paletteFor(QStringLiteral("wallpaper"), QStringLiteral("{\"dark\":{\"primary\":\"#abcdef\"},\"light\":{\"primary\":\"#123456\"}}"));
            QCOMPARE(wp.keys(), expectedKeys);
            QCOMPARE(wp.value(QStringLiteral("darkPrimary")).toString(), QStringLiteral("#abcdef"));
            QCOMPARE(wp.value(QStringLiteral("lightPrimary")).toString(), QStringLiteral("#123456"));
            QCOMPARE(pal->onColor(QColor(QStringLiteral("#ffffff"))), QColor(QStringLiteral("#000000")));
            QCOMPARE(pal->onColor(QColor(QStringLiteral("#000000"))), QColor(QStringLiteral("#ffffff")));
            QCOMPARE(pal->systemIcon(QStringLiteral("phosphor"), QString(), QStringLiteral("folder")), QString());
        }

        void keymapRegistryRoundTrip() {
            auto* km = CKeymapRegistry::instance();
            km->resetAll();
            QCOMPARE(km->defaultShortcut(QStringLiteral("copy")), QStringLiteral("Ctrl+C"));
            QCOMPARE(km->shortcutFor(QStringLiteral("copy")), QStringLiteral("Ctrl+C"));
            km->setShortcut(QStringLiteral("copy"), QStringLiteral("Ctrl+Shift+C"));
            QCOMPARE(km->shortcutFor(QStringLiteral("copy")), QStringLiteral("Ctrl+Shift+C"));
            QCOMPARE(km->findConflict(QStringLiteral("paste"), QStringLiteral("Ctrl+Shift+C")), QStringLiteral("copy"));
            QCOMPARE(km->keyEventToSequence(Qt::Key_F2, Qt::NoModifier, QString()), QStringLiteral("F2"));
            QCOMPARE(km->keyEventToSequence(Qt::Key_C, Qt::ControlModifier, QStringLiteral("c")), QStringLiteral("Ctrl+C"));
            km->resetShortcut(QStringLiteral("copy"));
            QCOMPARE(km->shortcutFor(QStringLiteral("copy")), QStringLiteral("Ctrl+C"));
        }

        void batchRenameModelModesAndConflicts() {
            CBatchRenameModel  model;
            const QVariantList items{
                QVariantMap{
                    {QStringLiteral("path"), QStringLiteral("/tmp/photo_1.jpg")}, {QStringLiteral("name"), QStringLiteral("photo_1.jpg")}, {QStringLiteral("is_dir"), false}},
                QVariantMap{
                    {QStringLiteral("path"), QStringLiteral("/tmp/photo_2.jpg")}, {QStringLiteral("name"), QStringLiteral("photo_2.jpg")}, {QStringLiteral("is_dir"), false}},
            };
            model.setItems(items);
            QCOMPARE(model.rowCount(), 2);

            // Mode 0: Find & Replace preserving extension
            model.updatePreview(0, QStringLiteral("photo"), QStringLiteral("img"), false, false, QString(), 1, QStringLiteral("lower"));
            QVERIFY(model.valid());
            QCOMPARE(model.changedCount(), 2);
            QVERIFY(!model.hasConflict());
            QCOMPARE(model.data(model.index(0, 0), CBatchRenameModel::NewNameRole).toString(), QStringLiteral("img_1.jpg"));
            const auto doc = QJsonDocument::fromJson(model.pairsJson().toUtf8());
            QVERIFY(doc.isArray());
            QCOMPARE(doc.array().size(), 2);

            // Duplicate collision detection
            model.updatePreview(0, QStringLiteral("photo_\\d+"), QStringLiteral("same"), true, false, QString(), 1, QStringLiteral("lower"));
            QVERIFY(model.hasConflict());
            QVERIFY(!model.valid());

            // Mode 1: Pattern
            model.updatePreview(1, QString(), QString(), false, false, QStringLiteral("trip_###"), 10, QStringLiteral("lower"));
            QVERIFY(model.valid());
            QCOMPARE(model.data(model.index(0, 0), CBatchRenameModel::NewNameRole).toString(), QStringLiteral("trip_010.jpg"));
            QCOMPARE(model.data(model.index(1, 0), CBatchRenameModel::NewNameRole).toString(), QStringLiteral("trip_011.jpg"));

            // Mode 2: Case
            model.updatePreview(2, QString(), QString(), false, false, QString(), 1, QStringLiteral("upper"));
            QVERIFY(model.valid());
            QCOMPARE(model.data(model.index(0, 0), CBatchRenameModel::NewNameRole).toString(), QStringLiteral("PHOTO_1.jpg"));
        }

        void sidebarModelSectionsFilteringAndIncrementalDiff() {
            CSidebarModel model;
            const QString placesJson = QStringLiteral("[{\"id\":\"pc\",\"kind\":\"pc\",\"name\":\"This PC\",\"path\":\"pc://\"},"
                                                      "{\"id\":\"home\",\"kind\":\"place\",\"name\":\"Home\",\"path\":\"/home/u\"},"
                                                      "{\"id\":\"smb1\",\"kind\":\"smb\",\"name\":\"NAS\",\"path\":\"/mnt/nas\"},"
                                                      "{\"id\":\"trash\",\"kind\":\"trash\",\"name\":\"Trash\",\"path\":\"trash:///\"}]");
            const QString drivesJson =
                QStringLiteral("[{\"device\":\"/dev/sda1\",\"name\":\"Root\",\"is_external\":false,\"is_mounted\":true,\"mount_point\":\"/\"},"
                               "{\"device\":\"/dev/sdb1\",\"name\":\"USB\",\"is_external\":true,\"is_mounted\":true,\"mount_point\":\"/media/usb\"},"
                               "{\"device\":\"mtp:1\",\"name\":\"Phone\",\"provider\":\"mtp\",\"is_external\":true,\"is_mounted\":false,\"mount_point\":\"\"}]");
            const QVariantList customTabs{QVariantMap{
                {QStringLiteral("id"), QStringLiteral("tab_1")},
                {QStringLiteral("name"), QStringLiteral("Work")},
                {QStringLiteral("items"),
                 QVariantList{QVariantMap{
                     {QStringLiteral("id"), QStringLiteral("i1")}, {QStringLiteral("name"), QStringLiteral("Code")}, {QStringLiteral("path"), QStringLiteral("/home/u/code")}}}},
            }};

            model.rebuild(placesJson, drivesJson, false, true, {}, {}, customTabs);
            QVERIFY(model.indexOfId(QStringLiteral("section:places")) >= 0);
            QVERIFY(model.indexOfId(QStringLiteral("home")) >= 0);
            QVERIFY(model.indexOfId(QStringLiteral("custom_item:tab_1:i1")) >= 0);
            QVERIFY(model.indexOfId(QStringLiteral("device:/dev/sda1")) >= 0);
            QVERIFY(model.indexOfId(QStringLiteral("device:mtp:1")) >= 0);
            QVERIFY(model.indexOfId(QStringLiteral("smb1")) >= 0);
            QCOMPARE(model.indexOfId(QStringLiteral("trash")), -1);
            QCOMPARE(model.trashPlace().value(QStringLiteral("id")).toString(), QStringLiteral("trash"));

            // Updating SMB connected status updates row in place via dataChanged without modelReset.
            QSignalSpy    dataSpy(&model, &QAbstractItemModel::dataChanged);
            QSignalSpy    connResetSpy(&model, &QAbstractItemModel::modelReset);
            const QString connectedPlacesJson = QStringLiteral("[{\"id\":\"pc\",\"kind\":\"pc\",\"name\":\"This PC\",\"path\":\"pc://\"},"
                                                               "{\"id\":\"home\",\"kind\":\"place\",\"name\":\"Home\",\"path\":\"/home/u\"},"
                                                               "{\"id\":\"smb1\",\"kind\":\"smb\",\"name\":\"NAS\",\"path\":\"/mnt/nas\",\"connected\":true},"
                                                               "{\"id\":\"trash\",\"kind\":\"trash\",\"name\":\"Trash\",\"path\":\"trash:///\"}]");
            model.rebuild(connectedPlacesJson, drivesJson, false, true, {}, {}, customTabs);
            QCOMPARE(connResetSpy.count(), 0);
            QVERIFY(dataSpy.count() >= 1);
            const int smbRow = model.indexOfId(QStringLiteral("smb1"));
            QVERIFY(smbRow >= 0);
            QCOMPARE(model.entryAt(smbRow).value(QStringLiteral("connected")).toBool(), true);

            // Collapsing drives removes drive rows incrementally while keeping the section header.
            QSignalSpy removeSpy(&model, &QAbstractItemModel::rowsRemoved);
            QSignalSpy resetSpy(&model, &QAbstractItemModel::modelReset);
            model.rebuild(placesJson, drivesJson, false, true, {}, QVariantMap{{QStringLiteral("drives"), true}}, customTabs);
            QCOMPARE(resetSpy.count(), 0);
            QVERIFY(removeSpy.count() > 0);
            QVERIFY(model.indexOfId(QStringLiteral("section:drives")) >= 0);
            QCOMPARE(model.indexOfId(QStringLiteral("device:/dev/sda1")), -1);

            // Picker mode hides section headers, pc, smb, and virtual mtp drives, while keeping gvfs-mtp and loop image mounts.
            const QString extendedDrivesJson = QStringLiteral(
                "[{\"device\":\"/dev/sda1\",\"name\":\"Root\",\"is_external\":false,\"is_mounted\":true,\"mount_point\":\"/\"},"
                "{\"device\":\"/dev/sdb1\",\"name\":\"USB\",\"is_external\":true,\"is_mounted\":true,\"mount_point\":\"/media/usb\"},"
                "{\"device\":\"mtp:1\",\"name\":\"Legacy Phone\",\"provider\":\"mtp\",\"is_external\":true,\"is_mounted\":false,\"mount_point\":\"\"},"
                "{\"device\":\"mtp://Pixel_8/\",\"name\":\"Pixel "
                "8\",\"provider\":\"gvfs-mtp\",\"is_external\":true,\"is_mounted\":true,\"mount_point\":\"/run/user/1000/gvfs/mtp:host=Pixel_8\"},"
                "{\"device\":\"/dev/loop1\",\"name\":\"Ubuntu ISO\",\"provider\":\"loop\",\"is_external\":true,\"is_mounted\":true,\"mount_point\":\"/run/media/u/Ubuntu\"}]");
            model.rebuild(placesJson, extendedDrivesJson, false, false, {}, {}, customTabs);
            QCOMPARE(model.indexOfId(QStringLiteral("device:/dev/sda1")), -1);
            const int gvfsRow = model.indexOfId(QStringLiteral("device:mtp://Pixel_8/"));
            const int loopRow = model.indexOfId(QStringLiteral("device:/dev/loop1"));
            QVERIFY(gvfsRow >= 0);
            QVERIFY(loopRow >= 0);
            QCOMPARE(model.entryAt(gvfsRow).value(QStringLiteral("icon")).toString(), QStringLiteral("device-mobile"));
            QCOMPARE(model.entryAt(gvfsRow).value(QStringLiteral("system_icon")).toString(), QStringLiteral("phone-symbolic"));
            QCOMPARE(model.entryAt(loopRow).value(QStringLiteral("icon")).toString(), QStringLiteral("disc"));
            QCOMPARE(model.entryAt(loopRow).value(QStringLiteral("system_icon")).toString(), QStringLiteral("media-optical"));

            model.rebuild(placesJson, extendedDrivesJson, true, true, {}, {}, customTabs);
            QCOMPARE(model.indexOfId(QStringLiteral("section:places")), -1);
            QCOMPARE(model.indexOfId(QStringLiteral("pc")), -1);
            QCOMPARE(model.indexOfId(QStringLiteral("device:mtp:1")), -1);
            QVERIFY(model.indexOfId(QStringLiteral("home")) >= 0);
            QVERIFY(model.indexOfId(QStringLiteral("device:/dev/sdb1")) >= 0);
            QVERIFY(model.indexOfId(QStringLiteral("device:mtp://Pixel_8/")) >= 0);
            QVERIFY(model.indexOfId(QStringLiteral("device:/dev/loop1")) >= 0);
        }

        void contextMenuControllerFilteringAndOrdering() {
            CContextMenuController controller;
            controller.resetActionOrder();

            const QStringList keys{QStringLiteral("open"), QStringLiteral("rename"), QStringLiteral("copy"), QStringLiteral("properties"), QString{}};
            QCOMPARE(controller.filterAndOrderIndices(keys, QStringLiteral("minimal"), {}), (QList<int>{1, 3, 4}));
            QCOMPARE(controller.filterAndOrderIndices(keys, QStringLiteral("custom"), QVariantMap{{QStringLiteral("rename"), true}}), (QList<int>{0, 2, 3, 4}));

            controller.saveActionOrder(QStringList{QStringLiteral("properties"), QStringLiteral("open")});
            QCOMPARE(controller.filterAndOrderIndices(keys, QStringLiteral("full"), {}), (QList<int>{3, 0, 1, 2, 4}));

            const QVariantList ordered = controller.orderActions(QVariantList{
                QVariantMap{{QStringLiteral("id"), QStringLiteral("copy")}},
                QVariantMap{{QStringLiteral("id"), QStringLiteral("open")}},
                QVariantMap{{QStringLiteral("id"), QStringLiteral("properties")}},
            });
            QCOMPARE(ordered.at(0).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("properties"));
            QCOMPARE(ordered.at(1).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("open"));
            QCOMPARE(ordered.at(2).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("copy"));
            controller.resetActionOrder();
        }

        void sessionControllerRoundTripSanitizeAndLocationParse() {
            CSessionController controller;
            QTemporaryDir      existingDir;
            QVERIFY(existingDir.isValid());
            const QString home = existingDir.path();

            const QString missingState = QStringLiteral("{\"location\":\"/nonexistent/path/loaf-test-xyz\",\"back\":[],\"forward\":[]}");
            const QString sanitized    = controller.sanitizeState(missingState, home);
            QVERIFY(sanitized.contains(home));
            QCOMPARE(controller.titleFromState(QStringLiteral("{\"location\":\"trash:///\"}"), home), QStringLiteral("Trash"));
            QCOMPARE(controller.titleFromState(QStringLiteral("{\"location\":\"archive:///tmp/data.zip#dir/sub\"}"), home), QStringLiteral("data.zip"));

            const QVariantList tabs{QVariantMap{
                {QStringLiteral("states"), QVariantList{QStringLiteral("{\"location\":\"") + home + QStringLiteral("\"}"), QString{}}},
                {QStringLiteral("split"), false},
                {QStringLiteral("active"), 0},
                {QStringLiteral("view"), QStringLiteral("files")},
            }};
            controller.saveSession(tabs, 0, 1280, 800, true, true);
            const QVariantMap loaded = controller.loadSession(home, QStringLiteral("This PC"), QStringLiteral("Settings"), false);
            QCOMPARE(loaded.value(QStringLiteral("valid")).toBool(), true);
            QCOMPARE(loaded.value(QStringLiteral("width")).toInt(), 1280);
            QCOMPARE(loaded.value(QStringLiteral("maximized")).toBool(), true);
            QCOMPARE(loaded.value(QStringLiteral("tabs")).toList().size(), 1);
            QCOMPARE(loaded.value(QStringLiteral("tabs")).toList().first().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Home"));

            const QStringList slugs{QStringLiteral("appearance"), QStringLiteral("files"), QStringLiteral("behavior")};
            QCOMPARE(controller.parseLocationInput(QStringLiteral("pc://"), slugs).value(QStringLiteral("kind")).toString(), QStringLiteral("pc"));
            const QVariantMap legacy = controller.parseLocationInput(QStringLiteral("settings://interface"), slugs);
            QCOMPARE(legacy.value(QStringLiteral("kind")).toString(), QStringLiteral("settings"));
            QCOMPARE(legacy.value(QStringLiteral("tabIndex")).toInt(), 0);
            const QVariantMap filesTab = controller.parseLocationInput(QStringLiteral("settings://files"), slugs);
            QCOMPARE(filesTab.value(QStringLiteral("tabIndex")).toInt(), 1);

            const QStringList decoded = CNativeBridge::instance()->urlsToPaths(
                QVariantList{QStringLiteral("file:///tmp/my%20file.txt"), QStringLiteral("mtp://phone/DCIM"), QStringLiteral("https://example.com")});
            QCOMPARE(decoded, (QStringList{QStringLiteral("/tmp/my file.txt"), QStringLiteral("mtp://phone/DCIM")}));
            QCOMPARE(CNativeBridge::instance()->fileUri(QStringLiteral("/tmp/a b.txt")), QStringLiteral("file:///tmp/a%20b.txt"));
        }

        void listColumnsControllerAndFormatCount() {
            CListColumnsController cols;
            cols.initialize(QStringLiteral(R"([{"key":"iso","label":"ISO","category":"Camera & Photo","width":90,"quick":false,"default_asc":true}])"));

            QCOMPARE(cols.colWidth(QStringLiteral("modified")), 150);
            QCOMPARE(cols.colWidth(QStringLiteral("iso")), 90);
            QCOMPARE(cols.visibleColumnKeys(), (QStringList{QStringLiteral("modified"), QStringLiteral("type"), QStringLiteral("size")}));
            QCOMPARE(cols.extraColumnsJson(), QStringLiteral("[]"));

            cols.setColWidth(QStringLiteral("size"), 10.0, false);
            QCOMPARE(cols.colWidth(QStringLiteral("size")), 56);
            cols.setColWidth(QStringLiteral("size"), 999.0, true);
            QCOMPARE(cols.colWidth(QStringLiteral("size")), 480);
            cols.resetColWidth(QStringLiteral("size"));
            QCOMPARE(cols.colWidth(QStringLiteral("size")), 80);

            cols.toggleColumn(QStringLiteral("iso"));
            QVERIFY(cols.isColumnVisible(QStringLiteral("iso")));
            QCOMPARE(cols.extraColumnsJson(), QStringLiteral("[\"iso\"]"));
            QCOMPARE(cols.filterColumns(QStringLiteral("Camera & Photo"), QStringLiteral("is")).size(), 1);
            QCOMPARE(cols.filterColumns(QStringLiteral("Basic"), QStringLiteral("is")).size(), 0);
            QCOMPARE(cols.activeHeaderColumns().size(), 5);

            cols.resetColumns();
            QCOMPARE(cols.visibleColumnKeys(), (QStringList{QStringLiteral("modified"), QStringLiteral("type"), QStringLiteral("size")}));
            QCOMPARE(cols.extraColumnsJson(), QStringLiteral("[]"));

            const auto* fmt = CLoafFormat::instance();
            QCOMPARE(fmt->formatCountWithSize(QStringLiteral("3 items"), QString{}, QStringLiteral("calculating")), QStringLiteral("3 items · …"));
            QCOMPARE(fmt->formatCountWithSize(QStringLiteral("3 items"), QStringLiteral("4 KB"), QStringLiteral("ready")), QStringLiteral("3 items · 4 KB"));
            QCOMPARE(fmt->formatCountWithSize(QStringLiteral("3 items"), QStringLiteral("4 KB"), QStringLiteral("used")), QStringLiteral("3 items · 4 KB used"));
            QCOMPARE(fmt->formatCountWithSize(QStringLiteral("3 items"), QStringLiteral("4 KB"), QStringLiteral("partial")), QStringLiteral("3 items · 4 KB (partial)"));
            QCOMPARE(fmt->formatCountWithSize(QStringLiteral("3 items"), QString{}, QStringLiteral("unavailable")), QStringLiteral("3 items · unavailable"));
            QCOMPARE(fmt->formatCountWithSize(QStringLiteral("3 items"), QString{}, QString{}), QStringLiteral("3 items"));
        }

        void elideFileNamePreservesExtension() {
            const auto* fmt = CLoafFormat::instance();
            QFont       font;
            font.setPixelSize(12);
            const QFontMetricsF fm(font);

            const QString       shortName = QStringLiteral("notes.txt");
            QCOMPARE(fmt->elideFileName(shortName, font, 120.0, 1, false), shortName);
            QCOMPARE(fmt->elideFileName(shortName, font, 120.0, 2, false), shortName);

            const QString longName = QStringLiteral("longfilesnamisuperlongfilenameexample.txt");
            const QString oneLine  = fmt->elideFileName(longName, font, 110.0, 1, false);
            QVERIFY2(oneLine.endsWith(QStringLiteral("\u2026.txt")), qPrintable(oneLine));
            QVERIFY2(oneLine.startsWith(QStringLiteral("long")), qPrintable(oneLine));
            QVERIFY(fm.horizontalAdvance(oneLine) <= 110.0);

            const QString     twoLines   = fmt->elideFileName(longName, font, 100.0, 2, false);
            const QStringList splitLines = twoLines.split(QLatin1Char('\n'));
            QCOMPARE(splitLines.size(), 2);
            QVERIFY2(splitLines.at(1).endsWith(QStringLiteral("\u2026.txt")), qPrintable(twoLines));
            for (const QString& line : splitLines) {
                QTextLayout layout(line, font);
                QTextOption opt;
                opt.setWrapMode(QTextOption::WrapAnywhere);
                layout.setTextOption(opt);
                layout.beginLayout();
                QTextLine first = layout.createLine();
                QVERIFY(first.isValid());
                first.setLineWidth(100.0);
                QVERIFY2(!layout.createLine().isValid(), qPrintable(line));
                layout.endLayout();
            }

            const QString tarArchive = fmt->elideFileName(QStringLiteral("backup_release_2026_12_13_full.tar.gz"), font, 120.0, 1, false);
            QVERIFY2(tarArchive.endsWith(QStringLiteral("\u2026.tar.gz")), qPrintable(tarArchive));

            const QString dirName = fmt->elideFileName(QStringLiteral("my_very_long_project_folder.v2"), font, 110.0, 1, true);
            QVERIFY2(dirName.endsWith(QStringLiteral("\u2026")), qPrintable(dirName));
            QVERIFY(!dirName.endsWith(QStringLiteral(".v2")));

            const QString dotfile = fmt->elideFileName(QStringLiteral(".very_long_hidden_configuration_file"), font, 110.0, 1, false);
            QVERIFY2(dotfile.endsWith(QStringLiteral("\u2026")), qPrintable(dotfile));

            const QString hiddenWithExt = fmt->elideFileName(QStringLiteral(".very_long_hidden_configuration.json"), font, 120.0, 1, false);
            QVERIFY2(hiddenWithExt.endsWith(QStringLiteral("\u2026.json")), qPrintable(hiddenWithExt));

            const QString searchPath = fmt->elideFileName(QStringLiteral("documents/very_long_quarterly_report.pdf"), font, 120.0, 1, false);
            QVERIFY2(searchPath.endsWith(QStringLiteral("\u2026.pdf")), qPrintable(searchPath));

            const QString dotInParentDir = fmt->elideFileName(QStringLiteral("release.v2/very_long_readme_without_ext"), font, 120.0, 1, false);
            QVERIFY2(dotInParentDir.endsWith(QStringLiteral("\u2026")), qPrintable(dotInParentDir));

            const QString spacedAfterDot = fmt->elideFileName(QStringLiteral("Release 2.0 - Complete changelog for all platforms"), font, 130.0, 1, false);
            QVERIFY2(spacedAfterDot.endsWith(QStringLiteral("\u2026")), qPrintable(spacedAfterDot));

            const QString tinyWidth = fmt->elideFileName(longName, font, 15.0, 1, false);
            QVERIFY(!tinyWidth.isEmpty());
            QCOMPARE(fmt->elideFileName(longName, font, 0.0, 1, false), longName);
        }

        void sessionResolveSavedDestination() {
            CSessionController session;
            const QString      existingDir = mTempConfig.path();
            const QString      dirState    = QStringLiteral("{\"location\":\"%1\"}").arg(existingDir);
            QCOMPARE(session.resolveSavedDestination(dirState, existingDir), existingDir);
            QCOMPARE(session.resolveSavedDestination(QStringLiteral("{\"location\":\"~\"}"), existingDir), existingDir);
            QCOMPARE(session.resolveSavedDestination(QStringLiteral("{\"location\":\"file://%1\"}").arg(existingDir), existingDir), existingDir);
            QCOMPARE(session.resolveSavedDestination(QStringLiteral("{\"location\":\"trash:///\"}"), existingDir), QString());
            QCOMPARE(session.resolveSavedDestination(QStringLiteral("{\"location\":\"mtp://loaf/deadbeef/Internal\"}"), existingDir),
                     QStringLiteral("mtp://loaf/deadbeef/Internal"));
            QCOMPARE(session.resolveSavedDestination(QStringLiteral("{\"location\":\"mtp://loaf/deadbeef/\"}"), existingDir), QString());
            QCOMPARE(session.resolveSavedDestination(QStringLiteral("{\"location\":\"/definitely-missing-loaf-dir-xyz\"}"), existingDir), QString());
        }

      private:
        QTemporaryDir mTempConfig;
    };

} // namespace loaf

QTEST_MAIN(loaf::CUiModelsTest)
#include "TestUiModels.moc"
