#include "terminal/ghostty/PngDecoder.hpp"
#include "terminal/ghostty/Terminal.hpp"

#include "qbuffer.h"
#include "qimage.h"
#include "qsignalspy.h"
#include "qtest.h"

#include <span>
#include <string_view>

using namespace loaf::terminal;

namespace {

    void feed(CGhosttyTerminal& term, std::string_view data) {
        term.writeVt(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(data.data()), data.size()));
    }

} // namespace

class CGhosttyTerminalTest : public QObject {
    Q_OBJECT

  private Q_SLOTS:
    void basicVtAndDirtyRows() {
        CGhosttyTerminal term(40, 10);
        QVERIFY(term.isValid());
        QCOMPARE(term.cols(), uint16_t(40));
        QCOMPARE(term.rows(), uint16_t(10));

        feed(term, "Hello \x1b[1;38;2;255;128;64mLoaf\x1b[0m!");
        const EDirtyState dirty = term.updateRenderState();
        QVERIFY(dirty != EDirtyState::Clean);

        std::vector<SRenderRow> rows;
        term.readDirtyRows(rows);
        QVERIFY(!rows.empty());
        QCOMPARE(rows[0].row, uint16_t(0));
        QCOMPARE(rows[0].cells[0].text, QStringLiteral("H"));
        QCOMPARE(rows[0].cells[6].text, QStringLiteral("L"));
        QVERIFY(rows[0].cells[6].bold);
        QVERIFY(rows[0].cells[6].hasExplicitFg);
        QCOMPARE(rows[0].cells[6].fg, QColor(255, 128, 64));

        term.cleanRenderState();
        QCOMPARE(term.updateRenderState(), EDirtyState::Clean);
    }

    void osc7PwdAndTitleAndSemanticPrompt() {
        CGhosttyTerminal term(80, 24);
        QSignalSpy       titleSpy(&term, &CGhosttyTerminal::titleChanged);
        QSignalSpy       pwdSpy(&term, &CGhosttyTerminal::pwdChanged);
        QSignalSpy       promptSpy(&term, &CGhosttyTerminal::promptStateChanged);

        feed(term, "\x1b]2;Loaf Shell\x07");
        QCOMPARE(titleSpy.count(), 1);
        QCOMPARE(term.title(), QStringLiteral("Loaf Shell"));

        feed(term, "\x1b]7;file:///tmp/my%20dir/sub\x1b\\");
        QCOMPARE(pwdSpy.count(), 1);
        QCOMPARE(term.pwd(), QStringLiteral("/tmp/my dir/sub"));

        // OSC 133 A -> B -> C -> D;0
        feed(term, "\x1b]133;A\x1b\\$ \x1b]133;B\x1b\\");
        QCOMPARE(term.promptState(), EPromptState::Input);
        QVERIFY(term.cursorAtPrompt());

        feed(term, "\x1b]133;C\x1b\\output\r\n\x1b]133;D;0\x1b\\");
        QCOMPARE(term.promptState(), EPromptState::Finished);
        QVERIFY(promptSpy.count() >= 4);
    }

    void selectionFormatterAndSearch() {
        CGhosttyTerminal term(40, 10);
        feed(term, "alpha beta gamma\r\nsecond beta line\r\n");

        term.selectionPress(6, 0, 49.0, 8.0, 1000000);
        term.selectionDrag(9, 0, 79.0, 8.0, 8, 160, false);
        term.selectionRelease(std::make_pair<uint16_t, uint16_t>(9, 0));

        QVERIFY(term.hasSelection());
        QCOMPARE(term.selectedText(), QStringLiteral("beta"));

        term.clearSelection();
        QVERIFY(!term.hasSelection());

        term.setSearchQuery(QStringLiteral("beta"));
        QCOMPARE(term.searchTotalMatches(), size_t(2));
        QVERIFY(term.searchNext());
        const auto highlights = term.viewportSearchHighlights();
        QVERIFY(!highlights.empty());
    }

    void keyPasteAndHyperlink() {
        CGhosttyTerminal term(80, 24);
        const QByteArray ctrlC = term.encodeKey(Qt::Key_C, Qt::ControlModifier, QString(), true, false);
        QCOMPARE(ctrlC, QByteArray("\x03", 1));

        QVERIFY(term.isPasteSafe(QStringLiteral("hello world")));
        QVERIFY(!term.isPasteSafe(QStringLiteral("rm -rf /\n")));

        // Enable bracketed paste mode (DEC 2004).
        feed(term, "\x1b[?2004h");
        QVERIFY(term.isBracketedPasteActive());
        const QByteArray bracketed = term.encodePaste(QStringLiteral("abc"));
        QVERIFY(bracketed.startsWith("\x1b[200~"));
        QVERIFY(bracketed.endsWith("\x1b[201~"));

        // OSC 8 hyperlink
        feed(term, "\x1b]8;;https://example.com\x1b\\link\x1b]8;;\x1b\\");
        QCOMPARE(term.hyperlinkAt(0, 0), QStringLiteral("https://example.com"));
        QCOMPARE(term.hyperlinkAt(10, 0), QString());
    }

    void resizeReflowAndWritePtyDeferred() {
        CGhosttyTerminal term(20, 5);
        QSignalSpy       writeSpy(&term, &CGhosttyTerminal::ptyWriteRequested);

        // Device Attributes query (CSI c) must queue and emit WRITE_PTY reply after vt_write returns.
        feed(term, "\x1b[c");
        QCOMPARE(writeSpy.count(), 1);
        QVERIFY(!writeSpy.at(0).at(0).toByteArray().isEmpty());

        term.resize(40, 10, 8, 16);
        QCOMPARE(term.cols(), uint16_t(40));
        QCOMPARE(term.rows(), uint16_t(10));
    }

    void kittyGraphicsPngDecodeEndToEnd() {
        registerGhosttyPngDecoder();

        QImage src(2, 2, QImage::Format_RGBA8888);
        src.fill(QColor(220, 80, 40, 255));
        QByteArray pngBytes;
        QBuffer    buf(&pngBytes);
        QVERIFY(buf.open(QIODevice::WriteOnly));
        QVERIFY(src.save(&buf, "PNG"));
        buf.close();

        const QByteArray b64 = pngBytes.toBase64();
        QByteArray       apc = "\x1b_Ga=T,f=100,i=42,c=2,r=1;";
        apc.append(b64);
        apc.append("\x1b\\");

        CGhosttyTerminal term(40, 10);
        term.resize(40, 10, 8, 16);
        term.writeVt(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(apc.constData()), static_cast<size_t>(apc.size())));

        QVERIFY(term.updateRenderState() != EDirtyState::Clean);
        std::vector<SImagePlacement> placements;
        term.readImagePlacements(placements);
        QCOMPARE(placements.size(), size_t(1));
        QCOMPARE(placements[0].imageId, uint32_t(42));

        QImage decoded;
        QVERIFY(term.copyImagePixels(42, decoded));
        QCOMPARE(decoded.width(), 2);
        QCOMPARE(decoded.height(), 2);
        QCOMPARE(decoded.pixelColor(0, 0), QColor(220, 80, 40, 255));
    }
};

QTEST_MAIN(CGhosttyTerminalTest)
#include "TestGhosttyTerminal.moc"
