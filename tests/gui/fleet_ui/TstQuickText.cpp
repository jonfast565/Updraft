// The terminal and the script editor as parts of a window: keys, clipboard, history and pictures.
#include "../support/QuickLook.h"
#include "Editor.h"
#include "support/Test.h"
#include "Terminal.h"

#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QInputMethodEvent>
#include <QShortcut>
#include <QTextBlock>

using namespace updraft;
using test::QuickLook;

namespace
{

#ifdef Q_OS_MACOS
constexpr Qt::KeyboardModifier kCtrl = Qt::MetaModifier;
constexpr Qt::KeyboardModifiers kClipboard = Qt::ControlModifier;
#else
constexpr Qt::KeyboardModifier kCtrl = Qt::ControlModifier;
constexpr Qt::KeyboardModifiers kClipboard = Qt::ControlModifier | Qt::ShiftModifier;
#endif

}

class TstQuickText
{
public:
    void cleanup() { quick_style::Theme::instance()->force(false); }

    void theTerminalTakesEveryKey()
    {
        Terminal terminal;

        REQUIRE(terminal.item->capturing());

        int stolen = 0;
        QShortcut find(QKeySequence(kCtrl | Qt::Key_C), terminal.window.get());

        const auto onActivated = [&]
        {
            ++stolen;
        };

        QObject::connect(&find, &QShortcut::activated, terminal.item, onActivated);
        terminal.key(Qt::Key_Tab);
        terminal.key(Qt::Key_Escape);
        terminal.key(Qt::Key_C, kCtrl);
        terminal.key(Qt::Key_Up);
        terminal.key(Qt::Key_Backtab, Qt::ShiftModifier);
        terminal.key(Qt::Key_Return);
        QTest::keyClick(terminal.window.get(), 'x');
        UPDRAFT_COMPARE(terminal.typed, QByteArray("\t\x1b\x03\x1b[A\x1b[Z\rx"));
        UPDRAFT_COMPARE(stolen, 0);
        REQUIRE(terminal.item->capturing());

        QInputMethodEvent composed;

        composed.setCommitString(QStringLiteral("é"));
        QCoreApplication::sendEvent(terminal.item, &composed);
        REQUIRE(terminal.typed.endsWith("é"));

        const QByteArray before = terminal.typed;

        terminal.key(Qt::Key_Escape, kCtrl | Qt::AltModifier | Qt::ShiftModifier);
        REQUIRE(!terminal.item->capturing());
        QTest::keyClick(terminal.window.get(), 'y');
        UPDRAFT_COMPARE(terminal.typed, before);
        QTest::mouseClick(terminal.window.get(), Qt::LeftButton, {}, terminal.cell(3, 3));
        REQUIRE(terminal.item->capturing());
        terminal.pane().setActive(false); // the shell ended: the keys are the window's again
        REQUIRE(!terminal.item->capturing());
        terminal.key(Qt::Key_C, kCtrl);
        UPDRAFT_COMPARE(stolen, 1);
        UPDRAFT_COMPARE(terminal.typed, before);
        UPDRAFT_COMPARE(QuickLook::unnamed(terminal.window.get()), QString());
    }

    void theTerminalSelectsAndUsesTheClipboard()
    {
        if (QGuiApplication::platformName() != u"offscreen")
        {
            UPDRAFT_SKIP("would use the real clipboard");
        }

        Terminal terminal;

        terminal.pane().write("echo one two\r\nplain");
        QTest::mouseDClick(terminal.window.get(), Qt::LeftButton, {}, terminal.cell(6, 0));
        UPDRAFT_COMPARE(terminal.pane().selectedText(), QString("one"));
        QTest::mousePress(terminal.window.get(), Qt::LeftButton, {}, terminal.cell(5, 0));
        QTest::mouseMove(terminal.window.get(), terminal.cell(1, 1));
        QTest::mouseRelease(terminal.window.get(), Qt::LeftButton, {}, terminal.cell(1, 1));
        UPDRAFT_COMPARE(terminal.pane().selectedText(), QString("one two\npl"));
        terminal.key(Qt::Key_C, kClipboard);
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), QString("one two\npl"));

        QString wanted;

        const auto onPasteRequested = [&](const QString& s)
        {
            wanted = s;
        };

        QObject::connect(&terminal.pane(), &fleet_ui::TerminalPane::pasteRequested, terminal.item, onPasteRequested);
        terminal.key(Qt::Key_V, kClipboard);
        UPDRAFT_COMPARE(wanted, QString("one two\npl"));
        REQUIRE(terminal.typed.isEmpty()); // only once the window has looked at it
        terminal.pane().write("\x1b]52;c;ZXZpbA==\x07\x1b]52;c;?\x07");
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), QString("one two\npl"));
    }

    // A program that asked for the mouse gets it, and with Shift the person does.
    void aProgramGetsTheMouse()
    {
        Terminal terminal;

        terminal.pane().write("\x1b[?1000h\x1b[?1006h");
        QTest::mouseClick(terminal.window.get(), Qt::LeftButton, {}, terminal.cell(2, 1));
        UPDRAFT_COMPARE(terminal.typed, QByteArray("\x1b[<0;3;2M\x1b[<0;3;2m"));
        terminal.typed.clear();
        QTest::mouseClick(terminal.window.get(), Qt::LeftButton, Qt::ShiftModifier, terminal.cell(2, 1));
        REQUIRE(terminal.typed.isEmpty());
    }

    void theHistoryStaysWhereItIsRead()
    {
        Terminal terminal;
        std::string much;

        for (int i = 0; i < 500; ++i)
        {
            much += "line " + std::to_string(i) + "\r\n";
        }

        terminal.pane().write(much);
        UPDRAFT_COMPARE(terminal.item->row(), terminal.item->lastRow());
        terminal.key(Qt::Key_PageUp, Qt::ShiftModifier);

        const int top = terminal.item->row();

        UPDRAFT_COMPARE(top, terminal.item->lastRow() - terminal.item->rows());
        terminal.pane().write("more\r\nmore\r\n");
        test::Wait::wait(30);
        UPDRAFT_COMPARE(terminal.item->row(), top);

        QWheelEvent wheel(terminal.cell(1, 1), terminal.window->mapToGlobal(terminal.cell(1, 1)), {}, { 0, 120 },
                          Qt::NoButton, {}, Qt::NoScrollPhase, false);

        QCoreApplication::sendEvent(terminal.window.get(), &wheel);
        UPDRAFT_COMPARE(terminal.item->row(), top - 3);
        QTest::keyClick(terminal.window.get(), 'x'); // typing goes back to the end
        UPDRAFT_COMPARE(terminal.item->row(), terminal.item->lastRow());

        const QSize grid = terminal.pane().grid();
        QSize told;

        const auto onResized = [&](int c, int r)
        {
            told = { c, r };
        };

        QObject::connect(&terminal.pane(), &fleet_ui::TerminalPane::resized, terminal.item, onResized);
        terminal.item->parentItem()->setSize({ 500, 260 });
        REQUIRE((told.width() < grid.width() && told.height() < grid.height()));
        UPDRAFT_COMPARE(told, terminal.pane().grid());
    }

    // The first output after a pause is drawn with the next frame; a stream of it, one picture at a time; then nothing.
    void outputIsDrawnInPictures()
    {
        Terminal terminal;

        test::Wait::wait(150);

        int frames = 0;

        const auto onAfterRendering = [&]
        {
            ++frames;
        };

        QObject::connect(terminal.window.get(), &QQuickWindow::afterRendering, terminal.item, onAfterRendering,
                         Qt::DirectConnection);
        terminal.pane().write("a");
        UPDRAFT_TRY(frames >= 1, 200);
        frames = 0;

        QElapsedTimer clock;

        clock.start();

        while (clock.elapsed() < 320)
        {
            terminal.pane().write("b");
            QCoreApplication::processEvents();
        }

        REQUIRE_MESSAGE((frames >= 3 && frames <= int(clock.elapsed() / 8) + 2), frames);
        terminal.pane().write("z");
        test::Wait::wait(100);
        frames = 0;
        test::Wait::wait(100);
        UPDRAFT_COMPARE(frames, 0);
    }

    // The bubble is as tall as its words, or they would stand on the page without a ground or a border.
    void aBubbleGoesRoundItsWords()
    {
        const QString words = QStringLiteral("Who asks, for how long, and which key signs it. ").repeated(6);
        const auto stage =
            QuickLook::stage("Updraft.Style", "UInfo", { 420, 260 }, { { "about", "this" }, { "words", words } });
        auto* info = stage->contentItem()->childItems().constFirst();

        info->setSize({ 28, 28 });
        info->setX(380);

        QObject* bubble = info->findChild<QObject*>(QStringLiteral("bubble"));

        REQUIRE(bubble);
        QMetaObject::invokeMethod(info, "click");
        UPDRAFT_TRY(bubble->property("opened").toBool(), 3000);

        const auto* ground = bubble->property("background").value<QQuickItem*>();
        const auto* text = bubble->property("contentItem").value<QQuickItem*>();

        REQUIRE((ground && text));
        REQUIRE(text->implicitHeight() > 40);
        REQUIRE_MESSAGE(ground->height() >= text->implicitHeight() + 20, ground->height());
        QuickLook::snapBoth(stage.get(), "bubble");
    }

    void theTerminalLooksRight()
    {
        Terminal terminal;

        terminal.pane().write(
            "\x1b[1;32mbuild-04\x1b[0m  Debian 13   up 12 days\r\n\r\nSERVICE         STATE   CPU\r\nnginx           \x1b[32m   ok\x1b[0m   0.4\r\n"
            "backup          \x1b[1;37;41mfailed\x1b[0m  0.0\r\n\r\n\x1b[33mwarning:\x1b[0m \x1b[3mdisk\x1b[0m \x1b[4m/srv\x1b[0m at 91%  │██░│ 中文\r\n$ ");
        QuickLook::snapBoth(terminal.window.get(), "trial-terminal");

        const QImage shot = terminal.window->grabWindow();

        REQUIRE(!shot.isNull());

        const auto at = [&](QPoint p)
        {
            return shot.pixelColor(p * shot.devicePixelRatio());
        };

        UPDRAFT_COMPARE(at(terminal.cell(60, 12)), QColor(0x17, 0x1a, 0x1f));
        UPDRAFT_COMPARE(at(terminal.cell(2, 7)), QColor(0xd6, 0xdc, 0xe3)); // the cursor
    }

    void editingLines()
    {
        Editor editor("bash", "one\n\ntwo\n  three");

        editor.all();
        editor.key(Qt::Key_Tab);
        UPDRAFT_COMPARE(editor.text(), QString("    one\n\n    two\n      three"));
        editor.all();
        editor.key(Qt::Key_Backtab, Qt::ShiftModifier);
        UPDRAFT_COMPARE(editor.text(), QString("one\n\ntwo\n  three"));
        editor.all();
        editor.doc->toggleComment();
        UPDRAFT_COMPARE(editor.text(), QString("# one\n\n# two\n  # three"));
        editor.all();
        editor.doc->toggleComment();
        UPDRAFT_COMPARE(editor.text(), QString("one\n\ntwo\n  three"));
        editor.undo(); // a whole toggle is one step
        UPDRAFT_COMPARE(editor.text(), QString("# one\n\n# two\n  # three"));
        editor.redo();
        editor.doc->goToLine(4);
        UPDRAFT_COMPARE(editor.doc->line(), 4);
        editor.end();
        editor.key(Qt::Key_Return, Qt::ShiftModifier); // never a line separator, and as far in as the line above
        editor.type("x");
        UPDRAFT_COMPARE(editor.text(), QString("one\n\ntwo\n  three\n  x"));
        UPDRAFT_COMPARE(editor.doc->document()->blockCount(), 5);
        editor.doc->setIndent(4, true);
        editor.key(Qt::Key_Tab);
        REQUIRE(editor.text().endsWith("x\t"));
        editor.doc->setIndent(4, false);
        editor.doc->setText("ab");
        editor.end();
        editor.key(Qt::Key_Tab);
        UPDRAFT_COMPARE(editor.text(), QString("ab  ")); // to the next stop
        editor.doc->setInterpreter("node");
        editor.doc->setText("x");
        editor.undo(); // a new script has no past
        UPDRAFT_COMPARE(editor.text(), QString("x"));
        editor.doc->toggleComment();
        UPDRAFT_COMPARE(editor.text(), QString("// x"));
        UPDRAFT_COMPARE(QuickLook::unnamed(editor.window.get()), QString());
    }

    void bracketsAndColours()
    {
        const QString text = "f() { echo \"}\" $(date) # }\n}";
        Editor editor("bash", text);

        editor.area->setProperty("cursorPosition", text.indexOf('{'));
        UPDRAFT_COMPARE(editor.doc->bracket(), int(text.indexOf('{')));
        UPDRAFT_COMPARE(editor.doc->partner(), int(text.size()) - 1);
        editor.area->setProperty("cursorPosition", text.indexOf("echo") + 2);
        UPDRAFT_COMPARE(editor.doc->partner(), -1);

        const auto comment = [&]
        {
            return editor.doc->document()->firstBlock().layout()->formats().constLast().format.foreground().color();
        };

        const QColor light = comment();

        quick_style::Theme::instance()->force(true);
        REQUIRE(comment() != light);
    }

    void findAndReplace()
    {
        Editor editor("sh", "Foo foo\nbar foo\n");

        UPDRAFT_COMPARE(editor.doc->find("foo", false, false, true), QString("3 found"));
        UPDRAFT_COMPARE(editor.start(), 0);
        editor.doc->find("foo", false, false, false);
        UPDRAFT_COMPARE(editor.start(), 4);
        editor.doc->find("foo", false, true, false);
        editor.doc->find("foo", false, true, false); // round to the first lower-case one
        UPDRAFT_COMPARE(editor.start(), 4);
        editor.doc->find("foo", true, true, false);
        UPDRAFT_COMPARE(editor.start(), 12);
        editor.doc->replaceOne("foo", "x", true);
        UPDRAFT_COMPARE(editor.text(), QString("Foo foo\nbar x\n"));
        UPDRAFT_COMPARE(editor.doc->replaceAll("foo", "foofoo", false),
                        QString("2 replaced")); // what it puts in is not searched again
        UPDRAFT_COMPARE(editor.text(), QString("foofoo foofoo\nbar x\n"));
        editor.undo();
        UPDRAFT_COMPARE(editor.text(), QString("Foo foo\nbar x\n"));
        UPDRAFT_COMPARE(editor.doc->find("nothing", false, false, false), QString("Not found"));
    }

    void completionByKeyboard()
    {
        Editor editor("python3", "continuation = 1\ncon");

        editor.end();
        editor.key(Qt::Key_Space, kCtrl);
        REQUIRE((editor.doc->words().contains("continue") && editor.doc->words().contains("continuation")));
        REQUIRE(QuickLook::item(editor.window.get(), "words"));
        QuickLook::snapBoth(editor.window.get(), "trial-editor");
        editor.type("tinue");
        UPDRAFT_COMPARE(editor.text(), QString("continuation = 1\ncontinue"));
        REQUIRE(editor.doc->words().isEmpty()); // nothing left to add
        editor.type("\b\b\b");
        editor.key(Qt::Key_Space, kCtrl);

        const QString second = editor.doc->words().value(1);

        editor.key(Qt::Key_Down);
        editor.key(Qt::Key_Return);
        UPDRAFT_COMPARE(editor.text(), "continuation = 1\n" + second);
        editor.key(Qt::Key_Return); // a new line again, now that the list is gone
        editor.type("con");
        editor.key(Qt::Key_Space, kCtrl);
        editor.key(Qt::Key_Escape);
        REQUIRE(editor.doc->words().isEmpty());
        REQUIRE(editor.text().endsWith("\ncon"));
    }

    void theLimitSizeStaysQuickToEdit()
    {
        QString body;

        while (body.size() < 47 * 1024)
        {
            body += "if [ \"$x\" = 'y' ]; then echo ${x} | grep -v \"a b\"; fi # note\n";
        }

        Editor editor("bash");
        QElapsedTimer timer;

        timer.start();
        editor.doc->setText(body);

        for (int i = 0; i < 20; ++i)
        {
            editor.type("x");
        }

        QuickLook::settle();
        editor.doc->goToLine(400);
        editor.doc->setInterpreter("perl");
        REQUIRE_MESSAGE(timer.restart() < 3000, "many lines");
        editor.doc->setText(QString(47 * 1024, u'/')); // one long line, all of a kind
        editor.type("s{(");
        QuickLook::settle();
        REQUIRE_MESSAGE(timer.restart() < 3000, "one line");
        editor.doc->setText(
            QStringLiteral("a=1;").repeated(12 * 1024)); // and one of many kinds, as a minified script has
        editor.type("s{(");
        QuickLook::settle();
        REQUIRE_MESSAGE(timer.elapsed() < 3000, timer.elapsed());
    }
};

UPDRAFT_CASE(TstQuickText, theTerminalTakesEveryKey)
UPDRAFT_CASE(TstQuickText, theTerminalSelectsAndUsesTheClipboard)
UPDRAFT_CASE(TstQuickText, aProgramGetsTheMouse)
UPDRAFT_CASE(TstQuickText, theHistoryStaysWhereItIsRead)
UPDRAFT_CASE(TstQuickText, outputIsDrawnInPictures)
UPDRAFT_CASE(TstQuickText, aBubbleGoesRoundItsWords)
UPDRAFT_CASE(TstQuickText, theTerminalLooksRight)
UPDRAFT_CASE(TstQuickText, editingLines)
UPDRAFT_CASE(TstQuickText, bracketsAndColours)
UPDRAFT_CASE(TstQuickText, findAndReplace)
UPDRAFT_CASE(TstQuickText, completionByKeyboard)
UPDRAFT_CASE(TstQuickText, theLimitSizeStaysQuickToEdit)
