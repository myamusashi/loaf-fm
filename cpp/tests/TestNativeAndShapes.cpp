#include "../m3shapes/Morph.h"
#include "../m3shapes/Shapes.h"
#include "../src/desktop/InputEventFilter.hpp"
#include "../src/desktop/MimeMatcher.hpp"
#include "../src/desktop/NativeBridge.hpp"
#include "../src/fs/file/FilePaneModel.hpp"
#include "../src/graphics/SelectionOverlayItem.hpp"

#include "qevent.h"
#include "qfont.h"
#include "qfontdatabase.h"
#include "qguiapplication.h"
#include "qqmlcomponent.h"
#include "qqmlengine.h"
#include "qquickitem.h"
#include "qquickwindow.h"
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
        void inputEventFilterWheelAndTrackpadScaling();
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

    void CNativeAndShapesTest::inputEventFilterWheelAndTrackpadScaling() {
        QVERIFY(qFuzzyCompare(CInputEventFilter::scrollMultiplier(33.0), 1.0));
        QVERIFY(qFuzzyCompare(CInputEventFilter::scrollMultiplier(100.0), 125.0 / 33.0));
        QVERIFY(qFuzzyCompare(CInputEventFilter::scrollMultiplier(1.0), 1.0 / 33.0));
        QVERIFY(qFuzzyCompare(CInputEventFilter::scrollMultiplier(200.0), 125.0 / 33.0));

        QQmlEngine    engine;
        QQmlComponent comp(&engine);
        comp.setData(
            R"(
            import QtQuick
            Item {
                width: 400
                height: 400
                Flickable {
                    id: vert
                    objectName: "vert"
                    x: 0; y: 0; width: 400; height: 300
                    contentWidth: 400; contentHeight: 3000
                    Flickable {
                        id: nestedHoriz
                        objectName: "nestedHoriz"
                        x: 0; y: 0; width: 400; height: 100
                        contentWidth: 2000; contentHeight: 100
                    }
                }
                Flickable {
                    id: tabStrip
                    objectName: "tabStrip"
                    x: 0; y: 300; width: 400; height: 100
                    interactive: false
                    contentWidth: 2000; contentHeight: 100
                }
            }
            )",
            QUrl());
        QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));

        QQuickWindow window;
        window.resize(400, 400);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* root = qobject_cast<QQuickItem*>(comp.create());
        QVERIFY(root != nullptr);
        root->setParentItem(window.contentItem());
        QCoreApplication::processEvents();

        auto* vert        = root->findChild<QQuickItem*>(QStringLiteral("vert"));
        auto* nestedHoriz = root->findChild<QQuickItem*>(QStringLiteral("nestedHoriz"));
        auto* tabStrip    = root->findChild<QQuickItem*>(QStringLiteral("tabStrip"));
        QVERIFY(vert != nullptr && nestedHoriz != nullptr && tabStrip != nullptr);

        CInputEventFilter filter;
        filter.setAnimate(false);
        QCoreApplication::instance()->installEventFilter(&filter);

        // 1. Discrete mouse wheel at 33% vs 100% (including Wayland-style non-null pixelDelta alongside angleDelta).
        filter.setScrollStrength(33.0);
        QWheelEvent mouse33(QPointF(200, 200), QPointF(200, 200), QPoint(0, -15), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&window, &mouse33);
        const double y33 = vert->property("contentY").toDouble();
        QVERIFY2(y33 >= 100.0, qPrintable(QStringLiteral("Expected >=100px at 33%%, got %1").arg(y33)));

        vert->setProperty("contentY", 0.0);
        filter.setScrollStrength(100.0);
        QWheelEvent mouse100(QPointF(200, 200), QPointF(200, 200), QPoint(0, -15), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&window, &mouse100);
        const double y100 = vert->property("contentY").toDouble();
        QVERIFY2(y100 > y33 * 3.5, qPrintable(QStringLiteral("Expected >3.5x speed at 100%% (%1 vs %2)").arg(y100).arg(y33)));

        // 2. Trackpad continuous scroll scales with scrollStrength too.
        vert->setProperty("contentY", 0.0);
        filter.setScrollStrength(33.0);
        QWheelEvent pad33(QPointF(200, 200), QPointF(200, 200), QPoint(0, -20), QPoint(0, -160), Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
        QCoreApplication::sendEvent(&window, &pad33);
        const double padY33 = vert->property("contentY").toDouble();
        QVERIFY(padY33 > 0.0);

        vert->setProperty("contentY", 0.0);
        filter.setScrollStrength(100.0);
        QWheelEvent pad100(QPointF(200, 200), QPointF(200, 200), QPoint(0, -20), QPoint(0, -160), Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
        QCoreApplication::sendEvent(&window, &pad100);
        const double padY100 = vert->property("contentY").toDouble();
        QVERIFY2(padY100 > padY33 * 3.5, qPrintable(QStringLiteral("Expected >3.5x trackpad speed at 100%% (%1 vs %2)").arg(padY100).arg(padY33)));

        // 3. Nested horizontal Flickable inside vertical Flickable: vertical wheel scrolls outer, horizontal scroll scrolls inner.
        vert->setProperty("contentY", 0.0);
        nestedHoriz->setProperty("contentX", 0.0);
        QWheelEvent vertOverNested(QPointF(200, 50), QPointF(200, 50), QPoint(0, 0), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&window, &vertOverNested);
        QVERIFY(vert->property("contentY").toDouble() > 0.0);
        QCOMPARE(nestedHoriz->property("contentX").toDouble(), 0.0);

        vert->setProperty("contentY", 0.0);
        QWheelEvent horizOverNested(QPointF(200, 50), QPointF(200, 50), QPoint(-20, -2), QPoint(-160, -16), Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
        QCoreApplication::sendEvent(&window, &horizOverNested);
        QVERIFY(nestedHoriz->property("contentX").toDouble() > 0.0);

        // 4. Non-interactive horizontal strip (TabStrip) still scrolls horizontally on vertical wheel.
        tabStrip->setProperty("contentX", 0.0);
        QWheelEvent wheelTab(QPointF(200, 350), QPointF(200, 350), QPoint(0, 0), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&window, &wheelTab);
        QVERIFY(tabStrip->property("contentX").toDouble() > 0.0);

        // 5. Animated discrete mouse wheel eases to target and stops on mouse press.
        vert->setProperty("contentY", 0.0);
        filter.setAnimate(true);
        filter.setScrollStrength(100.0);
        QWheelEvent animWheel(QPointF(200, 200), QPointF(200, 200), QPoint(0, 0), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&window, &animWheel);
        QTest::qWait(220);
        const double animY = vert->property("contentY").toDouble();
        QVERIFY2(animY > y33 * 3.5, qPrintable(QStringLiteral("Expected animated wheel to reach >3.5x at 100%% (%1 vs %2)").arg(animY).arg(y33)));

        delete root;
    }

} // namespace loaf

QTEST_MAIN(loaf::CNativeAndShapesTest)
#include "TestNativeAndShapes.moc"
