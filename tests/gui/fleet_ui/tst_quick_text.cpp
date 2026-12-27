// The terminal and the script editor as parts of a window: keys, clipboard, history and pictures.
#include "../support/QuickLook.h"
#include "updraft/code_edit/ScriptDocument.h"
#include "updraft/fleet_ui/TerminalItem.h"

#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QShortcut>
#include <QTextBlock>

using namespace updraft;
using code_edit::ScriptDocument;
using fleet_ui::TerminalItem;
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

struct Terminal
{
    std::unique_ptr<QQuickWindow> window = QuickLook::stage("Updraft.Fleet", "TerminalPad", { 820, 420 });
    TerminalItem* item = qobject_cast<TerminalItem*>(QuickLook::item(window.get(), "terminal"));
    QByteArray typed;

    explicit Terminal(bool active = true)
    {
        REQUIRE(item);
        item->pane()->setActive(active);
        QObject::connect(item->pane(), &fleet_ui::TerminalPane::typed, item,
                         [this](const QByteArray& b)
                         {
                             typed += b;
                         });
    }

    fleet_ui::TerminalPane& pane() const { return *item->pane(); }

    void key(int k, Qt::KeyboardModifiers m = {}) const { QTest::keyClick(window.get(), Qt::Key(k), m); }

    QPoint cell(int col, int row) const
    {
        const QSizeF c = item->pane()->cell();
        return item->mapToScene({ 6 + (col + 0.5) * c.width(), 6 + (row + 0.5) * c.height() }).toPoint();
    }
};

struct Editor
{
    std::unique_ptr<QQuickWindow> window = QuickLook::stage("Updraft.Code", "ScriptPad", { 720, 420 });
    QQuickItem* area = QuickLook::item(window.get(), "script");
    ScriptDocument* doc = window->contentItem()->findChild<ScriptDocument*>();

    explicit Editor(const QString& interpreter, const QString& text = {})
    {
        REQUIRE((area && doc && doc->document()));
        doc->setInterpreter(interpreter);
        doc->setText(text);
    }

    QString text() const { return doc->document()->toPlainText(); }

    void key(int k, Qt::KeyboardModifiers m = {}) const { QTest::keyClick(window.get(), Qt::Key(k), m); }

    void type(const char* s) const
    {
        for (; *s; ++s)
        {
            QTest::keyClick(window.get(), *s);
        }
    }

    void all() const { QMetaObject::invokeMethod(area, "selectAll"); }

    void undo() const { QMetaObject::invokeMethod(area, "undo"); }

    void redo() const { QMetaObject::invokeMethod(area, "redo"); }

    int start() const { return area->property("selectionStart").toInt(); }

    void end() const { area->setProperty("cursorPosition", area->property("length")); }
};

} // namespace

class TstQuickText
{
public:
    void cleanup() { quick_style::Theme::instance()->force(false); }

    void theTerminalTakesEveryKey()
    {
        Terminal t;
        REQUIRE(t.item->capturing());
        int stolen = 0;
        QShortcut find(QKeySequence(kCtrl | Qt::Key_C), t.window.get());
        QObject::connect(&find, &QShortcut::activated, t.item,
                         [&]
                         {
                             ++stolen;
                         });
        t.key(Qt::Key_Tab);
        t.key(Qt::Key_Escape);
        t.key(Qt::Key_C, kCtrl);
        t.key(Qt::Key_Up);
        t.key(Qt::Key_Backtab, Qt::ShiftModifier);
        t.key(Qt::Key_Return);
        QTest::keyClick(t.window.get(), 'x');
        UPDRAFT_COMPARE(t.typed, QByteArray("\t\x1b\x03\x1b[A\x1b[Z\rx"));
        UPDRAFT_COMPARE(stolen, 0);
        REQUIRE(t.item->capturing());
        QInputMethodEvent composed;
        composed.setCommitString(QStringLiteral("é"));
        QCoreApplication::sendEvent(t.item, &composed);
        REQUIRE(t.typed.endsWith("é"));
        const QByteArray before = t.typed;
        t.key(Qt::Key_Escape, kCtrl | Qt::AltModifier | Qt::ShiftModifier);
        REQUIRE(!t.item->capturing());
        QTest::keyClick(t.window.get(), 'y');
        UPDRAFT_COMPARE(t.typed, before);
        QTest::mouseClick(t.window.get(), Qt::LeftButton, {}, t.cell(3, 3));
        REQUIRE(t.item->capturing());
        t.pane().setActive(false); // the shell ended: the keys are the window's again
        REQUIRE(!t.item->capturing());
        t.key(Qt::Key_C, kCtrl);
        UPDRAFT_COMPARE(stolen, 1);
        UPDRAFT_COMPARE(t.typed, before);
        UPDRAFT_COMPARE(QuickLook::unnamed(t.window.get()), QString());
    }

    void theTerminalSelectsAndUsesTheClipboard()
    {
        if (QGuiApplication::platformName() != u"offscreen")
        {
            UPDRAFT_SKIP("would use the real clipboard");
        }

        Terminal t;
        t.pane().write("echo one two\r\nplain");
        QTest::mouseDClick(t.window.get(), Qt::LeftButton, {}, t.cell(6, 0));
        UPDRAFT_COMPARE(t.pane().selectedText(), QString("one"));
        QTest::mousePress(t.window.get(), Qt::LeftButton, {}, t.cell(5, 0));
        QTest::mouseMove(t.window.get(), t.cell(1, 1));
        QTest::mouseRelease(t.window.get(), Qt::LeftButton, {}, t.cell(1, 1));
        UPDRAFT_COMPARE(t.pane().selectedText(), QString("one two\npl"));
        t.key(Qt::Key_C, kClipboard);
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), QString("one two\npl"));
        QString wanted;
        QObject::connect(&t.pane(), &fleet_ui::TerminalPane::pasteRequested, t.item,
                         [&](const QString& s)
                         {
                             wanted = s;
                         });
        t.key(Qt::Key_V, kClipboard);
        UPDRAFT_COMPARE(wanted, QString("one two\npl"));
        REQUIRE(t.typed.isEmpty()); // only once the window has looked at it
        t.pane().write("\x1b]52;c;ZXZpbA==\x07\x1b]52;c;?\x07");
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), QString("one two\npl"));
    }

    // A program that asked for the mouse gets it, and with Shift the person does.
    void aProgramGetsTheMouse()
    {
        Terminal t;
        t.pane().write("\x1b[?1000h\x1b[?1006h");
        QTest::mouseClick(t.window.get(), Qt::LeftButton, {}, t.cell(2, 1));
        UPDRAFT_COMPARE(t.typed, QByteArray("\x1b[<0;3;2M\x1b[<0;3;2m"));
        t.typed.clear();
        QTest::mouseClick(t.window.get(), Qt::LeftButton, Qt::ShiftModifier, t.cell(2, 1));
        REQUIRE(t.typed.isEmpty());
    }

    void theHistoryStaysWhereItIsRead()
    {
        Terminal t;
        std::string much;

        for (int i = 0; i < 500; ++i)
        {
            much += "line " + std::to_string(i) + "\r\n";
        }

        t.pane().write(much);
        UPDRAFT_COMPARE(t.item->row(), t.item->lastRow());
        t.key(Qt::Key_PageUp, Qt::ShiftModifier);
        const int top = t.item->row();
        UPDRAFT_COMPARE(top, t.item->lastRow() - t.item->rows());
        t.pane().write("more\r\nmore\r\n");
        test::Wait::wait(30);
        UPDRAFT_COMPARE(t.item->row(), top);
        QWheelEvent wheel(t.cell(1, 1), t.window->mapToGlobal(t.cell(1, 1)), {}, { 0, 120 }, Qt::NoButton, {},
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(t.window.get(), &wheel);
        UPDRAFT_COMPARE(t.item->row(), top - 3);
        QTest::keyClick(t.window.get(), 'x'); // typing goes back to the end
        UPDRAFT_COMPARE(t.item->row(), t.item->lastRow());
        const QSize grid = t.pane().grid();
        QSize told;
        QObject::connect(&t.pane(), &fleet_ui::TerminalPane::resized, t.item,
                         [&](int c, int r)
                         {
                             told = { c, r };
                         });
        t.item->parentItem()->setSize({ 500, 260 });
        REQUIRE((told.width() < grid.width() && told.height() < grid.height()));
        UPDRAFT_COMPARE(told, t.pane().grid());
    }

    // The first output after a pause is drawn with the next frame; a stream of it, one picture at a time; then nothing.
    void outputIsDrawnInPictures()
    {
        Terminal t;
        test::Wait::wait(150);
        int frames = 0;
        QObject::connect(
            t.window.get(), &QQuickWindow::afterRendering, t.item,
            [&]
            {
                ++frames;
            },
            Qt::DirectConnection);
        t.pane().write("a");
        UPDRAFT_TRY(frames >= 1, 200);
        frames = 0;
        QElapsedTimer clock;
        clock.start();

        while (clock.elapsed() < 320)
        {
            t.pane().write("b");
            QCoreApplication::processEvents();
        }

        REQUIRE_MESSAGE((frames >= 3 && frames <= int(clock.elapsed() / 8) + 2), frames);
        t.pane().write("z");
        test::Wait::wait(100);
        frames = 0;
        test::Wait::wait(100);
        UPDRAFT_COMPARE(frames, 0);
    }

    // The bubble is as tall as its words, or they would stand on the page without a ground or a border.
    void aBubbleGoesRoundItsWords()
    {
        const QString words = QStringLiteral("Who asks, for how long, and which key signs it. ").repeated(6);
        const auto w =
            QuickLook::stage("Updraft.Style", "UInfo", { 420, 260 }, { { "about", "this" }, { "words", words } });
        auto* info = w->contentItem()->childItems().constFirst();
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
        QuickLook::snapBoth(w.get(), "bubble");
    }

    void theTerminalLooksRight()
    {
        Terminal t;
        t.pane().write(
            "\x1b[1;32mbuild-04\x1b[0m  Debian 13   up 12 days\r\n\r\nSERVICE         STATE   CPU\r\nnginx           \x1b[32m   ok\x1b[0m   0.4\r\n"
            "backup          \x1b[1;37;41mfailed\x1b[0m  0.0\r\n\r\n\x1b[33mwarning:\x1b[0m \x1b[3mdisk\x1b[0m \x1b[4m/srv\x1b[0m at 91%  │██░│ 中文\r\n$ ");
        QuickLook::snapBoth(t.window.get(), "trial-terminal");
        const QImage shot = t.window->grabWindow();
        REQUIRE(!shot.isNull());
        const auto at = [&](QPoint p)
        {
            return shot.pixelColor(p * shot.devicePixelRatio());
        };

        UPDRAFT_COMPARE(at(t.cell(60, 12)), QColor(0x17, 0x1a, 0x1f));
        UPDRAFT_COMPARE(at(t.cell(2, 7)), QColor(0xd6, 0xdc, 0xe3)); // the cursor
    }

    void editingLines()
    {
        Editor e("bash", "one\n\ntwo\n  three");
        e.all();
        e.key(Qt::Key_Tab);
        UPDRAFT_COMPARE(e.text(), QString("    one\n\n    two\n      three"));
        e.all();
        e.key(Qt::Key_Backtab, Qt::ShiftModifier);
        UPDRAFT_COMPARE(e.text(), QString("one\n\ntwo\n  three"));
        e.all();
        e.doc->toggleComment();
        UPDRAFT_COMPARE(e.text(), QString("# one\n\n# two\n  # three"));
        e.all();
        e.doc->toggleComment();
        UPDRAFT_COMPARE(e.text(), QString("one\n\ntwo\n  three"));
        e.undo(); // a whole toggle is one step
        UPDRAFT_COMPARE(e.text(), QString("# one\n\n# two\n  # three"));
        e.redo();
        e.doc->goToLine(4);
        UPDRAFT_COMPARE(e.doc->line(), 4);
        e.end();
        e.key(Qt::Key_Return, Qt::ShiftModifier); // never a line separator, and as far in as the line above
        e.type("x");
        UPDRAFT_COMPARE(e.text(), QString("one\n\ntwo\n  three\n  x"));
        UPDRAFT_COMPARE(e.doc->document()->blockCount(), 5);
        e.doc->setIndent(4, true);
        e.key(Qt::Key_Tab);
        REQUIRE(e.text().endsWith("x\t"));
        e.doc->setIndent(4, false);
        e.doc->setText("ab");
        e.end();
        e.key(Qt::Key_Tab);
        UPDRAFT_COMPARE(e.text(), QString("ab  ")); // to the next stop
        e.doc->setInterpreter("node");
        e.doc->setText("x");
        e.undo(); // a new script has no past
        UPDRAFT_COMPARE(e.text(), QString("x"));
        e.doc->toggleComment();
        UPDRAFT_COMPARE(e.text(), QString("// x"));
        UPDRAFT_COMPARE(QuickLook::unnamed(e.window.get()), QString());
    }

    void bracketsAndColours()
    {
        const QString text = "f() { echo \"}\" $(date) # }\n}";
        Editor e("bash", text);
        e.area->setProperty("cursorPosition", text.indexOf('{'));
        UPDRAFT_COMPARE(e.doc->bracket(), int(text.indexOf('{')));
        UPDRAFT_COMPARE(e.doc->partner(), int(text.size()) - 1);
        e.area->setProperty("cursorPosition", text.indexOf("echo") + 2);
        UPDRAFT_COMPARE(e.doc->partner(), -1);
        const auto comment = [&]
        {
            return e.doc->document()->firstBlock().layout()->formats().constLast().format.foreground().color();
        };

        const QColor light = comment();
        quick_style::Theme::instance()->force(true);
        REQUIRE(comment() != light);
    }

    void findAndReplace()
    {
        Editor e("sh", "Foo foo\nbar foo\n");
        UPDRAFT_COMPARE(e.doc->find("foo", false, false, true), QString("3 found"));
        UPDRAFT_COMPARE(e.start(), 0);
        e.doc->find("foo", false, false, false);
        UPDRAFT_COMPARE(e.start(), 4);
        e.doc->find("foo", false, true, false);
        e.doc->find("foo", false, true, false); // round to the first lower-case one
        UPDRAFT_COMPARE(e.start(), 4);
        e.doc->find("foo", true, true, false);
        UPDRAFT_COMPARE(e.start(), 12);
        e.doc->replaceOne("foo", "x", true);
        UPDRAFT_COMPARE(e.text(), QString("Foo foo\nbar x\n"));
        UPDRAFT_COMPARE(e.doc->replaceAll("foo", "foofoo", false),
                        QString("2 replaced")); // what it puts in is not searched again
        UPDRAFT_COMPARE(e.text(), QString("foofoo foofoo\nbar x\n"));
        e.undo();
        UPDRAFT_COMPARE(e.text(), QString("Foo foo\nbar x\n"));
        UPDRAFT_COMPARE(e.doc->find("nothing", false, false, false), QString("Not found"));
    }

    void completionByKeyboard()
    {
        Editor e("python3", "continuation = 1\ncon");
        e.end();
        e.key(Qt::Key_Space, kCtrl);
        REQUIRE((e.doc->words().contains("continue") && e.doc->words().contains("continuation")));
        REQUIRE(QuickLook::item(e.window.get(), "words"));
        QuickLook::snapBoth(e.window.get(), "trial-editor");
        e.type("tinue");
        UPDRAFT_COMPARE(e.text(), QString("continuation = 1\ncontinue"));
        REQUIRE(e.doc->words().isEmpty()); // nothing left to add
        e.type("\b\b\b");
        e.key(Qt::Key_Space, kCtrl);
        const QString second = e.doc->words().value(1);
        e.key(Qt::Key_Down);
        e.key(Qt::Key_Return);
        UPDRAFT_COMPARE(e.text(), "continuation = 1\n" + second);
        e.key(Qt::Key_Return); // a new line again, now that the list is gone
        e.type("con");
        e.key(Qt::Key_Space, kCtrl);
        e.key(Qt::Key_Escape);
        REQUIRE(e.doc->words().isEmpty());
        REQUIRE(e.text().endsWith("\ncon"));
    }

    void theLimitSizeStaysQuickToEdit()
    {
        QString body;

        while (body.size() < 47 * 1024)
        {
            body += "if [ \"$x\" = 'y' ]; then echo ${x} | grep -v \"a b\"; fi # note\n";
        }

        Editor e("bash");
        QElapsedTimer t;
        t.start();
        e.doc->setText(body);

        for (int i = 0; i < 20; ++i)
        {
            e.type("x");
        }

        QuickLook::settle();
        e.doc->goToLine(400);
        e.doc->setInterpreter("perl");
        REQUIRE_MESSAGE(t.restart() < 3000, "many lines");
        e.doc->setText(QString(47 * 1024, u'/')); // one long line, all of a kind
        e.type("s{(");
        QuickLook::settle();
        REQUIRE_MESSAGE(t.restart() < 3000, "one line");
        e.doc->setText(QStringLiteral("a=1;").repeated(12 * 1024)); // and one of many kinds, as a minified script has
        e.type("s{(");
        QuickLook::settle();
        REQUIRE_MESSAGE(t.elapsed() < 3000, t.elapsed());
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
