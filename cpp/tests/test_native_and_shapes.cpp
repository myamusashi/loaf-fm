#include "../m3shapes/morph.h"
#include "../m3shapes/shapes.h"
#include "../src/desktop/mime_matcher.hpp"
#include "../src/desktop/native_bridge.hpp"
#include "../src/fs/file_pane_model.hpp"
#include "../src/graphics/selection_overlay_item.hpp"

#include "qfont.h"
#include "qfontdatabase.h"
#include "qguiapplication.h"
#include "qtest.h"

namespace loaf {

    class CNativeAndShapesTest : public QObject {
        Q_OBJECT

      private slots:
        void mimeMatcherDistinguishesCompoundExtensions();
        void mimeMatcherUsesMimeInheritance();
        void mimeMatcherHandlesExtensionlessNames();
        void mimeMatcherRejectsUnknownFilterTypes();
        void m3shapesCatalogAndMorphAreValid();
        void nativeBridgeDecodesFileUrisAndPreservesFontSizeAndFifoOpens();
        void selectionOverlayGeometryAndBandHits();
    };

    void CNativeAndShapesTest::mimeMatcherDistinguishesCompoundExtensions() {
        const CMimeFilterMatcher matcher({QStringLiteral("application/x-compressed-tar")});
        QVERIFY(matcher.matches(QStringLiteral("a.tar.gz")));
        QVERIFY(!matcher.matches(QStringLiteral("b.gz")));
    }

    void CNativeAndShapesTest::mimeMatcherUsesMimeInheritance() {
        const CMimeFilterMatcher matcher({QStringLiteral("text/plain")});
        QVERIFY(matcher.matches(QStringLiteral("notes.md")));
    }

    void CNativeAndShapesTest::mimeMatcherHandlesExtensionlessNames() {
        const CMimeFilterMatcher matcher({QStringLiteral("text/x-makefile")});
        QVERIFY(matcher.matches(QStringLiteral("Makefile")));
    }

    void CNativeAndShapesTest::mimeMatcherRejectsUnknownFilterTypes() {
        const CMimeFilterMatcher matcher({QStringLiteral("application/x-definitely-unknown-loaf-mime")});
        QVERIFY(!matcher.matches(QStringLiteral("photo.png")));
    }

    void CNativeAndShapesTest::m3shapesCatalogAndMorphAreValid() {
        for (int i = 0; i < static_cast<int>(m3shapes::ShapeType::Heart) + 1; ++i) {
            const auto shape = m3shapes::MaterialShapes::get(static_cast<m3shapes::ShapeType>(i));
            QVERIFY(!shape.cubics().empty());
        }
        const auto            circle = m3shapes::MaterialShapes::get(m3shapes::ShapeType::Circle);
        const auto            heart  = m3shapes::MaterialShapes::get(m3shapes::ShapeType::Heart);
        const m3shapes::Morph morph(circle, heart);
        QVERIFY(!morph.asCubics(0.5F).empty());
    }

    void CNativeAndShapesTest::nativeBridgeDecodesFileUrisAndPreservesFontSizeAndFifoOpens() {
        const QStringList decoded = CNativeBridge::decodeOpenPaths({
            QStringLiteral("file:///tmp/My%20Folder/doc.txt"),
            QStringLiteral("file:///tmp/bad%00path"),
            QStringLiteral("file://evil.example/etc/passwd"),
            QStringLiteral("mtp://2f74657374/Internal"),
            QStringLiteral("/tmp/plain"),
        });
        QCOMPARE(decoded, (QStringList{QStringLiteral("/tmp/My Folder/doc.txt"), QStringLiteral("mtp://2f74657374/Internal"), QStringLiteral("/tmp/plain")}));

        // setApplicationFont takes CSS weight (400), NOT scale factor (regression check for F-BLK-07 1.6x blowup).
        const QFont baseFont = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
        CNativeBridge::instance()->setApplicationFont(baseFont.family(), 400);
        const QFont afterFont = QGuiApplication::font();
        QCOMPARE(afterFont.pointSizeF(), baseFont.pointSizeF());
        QCOMPARE(afterFont.weight(), QFont::Normal);

        // configureStartup + queueOpen preserve FIFO order and return QStringList from takePendingOpen().
        CNativeBridge::instance()->configureStartup({QStringLiteral("/tmp/a")}, QStringLiteral("mini"), true, false, nullptr);
        QCOMPARE(CNativeBridge::instance()->startupMode(), QStringLiteral("mini"));
        CNativeBridge::instance()->queueOpen({QStringLiteral("file:///tmp/b%20c")}, QStringLiteral("tab"));
        const QStringList pending = CNativeBridge::instance()->takePendingOpen();
        QCOMPARE(pending, (QStringList{QStringLiteral("/tmp/a"), QStringLiteral("/tmp/b c")}));
        QVERIFY(CNativeBridge::instance()->takePendingOpen().isEmpty());
    }

    void CNativeAndShapesTest::selectionOverlayGeometryAndBandHits() {
        CFilePaneModel        model;
        std::vector<EntryPtr> rows;
        for (int i = 0; i < 6; ++i) {
            auto entry       = std::make_shared<SFileEntry>();
            entry->name      = (i < 3 ? "a_" : "b_") + std::to_string(i) + ".txt";
            entry->nameLower = entry->name;
            entry->path      = "/tmp/" + entry->name;
            entry->category  = i < 3 ? "text" : "image";
            rows.push_back(std::move(entry));
        }
        model.applyRowsForTesting(rows);
        model.select_paths({QStringLiteral("/tmp/a_0.txt"), QStringLiteral("/tmp/a_1.txt"), QStringLiteral("/tmp/b_3.txt")});

        CSelectionOverlayItem overlay;
        overlay.updateGridSelection(&model, 3, 100.0, 80.0, 0.0, 0.0, 300.0);
        QCOMPARE(overlay.computedRectangles().size(), 3U);
        QCOMPARE(overlay.computedRectangles()[0], QRectF(0.0, 0.0, 100.0, 80.0));
        QCOMPARE(overlay.computedRectangles()[1], QRectF(100.0, 0.0, 100.0, 80.0));
        QCOMPARE(overlay.computedRectangles()[2], QRectF(0.0, 80.0, 100.0, 80.0));

        // Adjacent selected rows 0 and 1 join across the 4px spacing; row 3 stands alone.
        overlay.updateListSelection(&model, 40.0, 4.0, 36.0, 40.0, 500.0, 0.0, 0.0, 400.0, 0, 5, QVariantMap{});
        QCOMPARE(overlay.computedRectangles().size(), 3U);
        QCOMPARE(overlay.computedRectangles()[0], QRectF(2.0, 42.0, 496.0, 42.0));
        QCOMPARE(overlay.computedRectangles()[1], QRectF(2.0, 84.0, 496.0, 38.0));
        QCOMPARE(overlay.computedRectangles()[2], QRectF(2.0, 174.0, 496.0, 36.0));

        // Grid and list marquee hit-testing.
        QCOMPARE(model.gridBandHits(10.0, 10.0, 150.0, 50.0, 100.0, 80.0, 3), (QList<int>{0, 1}));
        QCOMPARE(model.listBandHits(10.0, 80.0, 40.0, 4.0, 36.0, 0.0, QVariantMap{}), (QList<int>{0, 1, 2}));

        overlay.clearRectangles();
        QVERIFY(overlay.computedRectangles().empty());
    }

} // namespace loaf

QTEST_MAIN(loaf::CNativeAndShapesTest)
#include "test_native_and_shapes.moc"
