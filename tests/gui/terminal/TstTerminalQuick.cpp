// The Qt Quick console's terminal, end to end with real parts: the fleet server with its relay, an agent whose owner
// allowed it, and a shell with a home folder of its own. UPDRAFT_SCREENSHOTS=<dir> saves the window in light and dark
// mode.
#include "../../terminal/Shells.h"
#include "support/Fetch.h"
#include "support/Test.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "TerminalQuickRig.h"
#include "Typed.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/session_ui/TerminalDesk.h"
#include "updraft/session_ui/TerminalItem.h"
#include "updraft/ui/QtAgentClient.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTimer>

using namespace updraft;
using fleet_ui::TerminalDesk;
using termtest::Shells;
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

class TstTerminalQuick
{
public:
    void cleanup() { keys::KeyRing::use(nullptr); }

    void fromAskingToTheShellsEnd()
    {
        TerminalQuickRig rig;
        ui::QtAgentClient tray(
            { QString::fromStdString(rig.dir.filePath("a")) }); // what the tray app at the machine hears
        QSignalSpy told(&tray, &ui::QtAgentClient::sessionNotice);

        tray.start();
        UPDRAFT_TRY(tray.connected(), 5000);
        UPDRAFT_COMPARE(QuickLook::unnamed(rig.c->w()), QString());
        QuickLook::snapBoth(rig.c->w(), "session-1-terminal-ask");
        rig.start();
        REQUIRE((!rig.desk()->verifying() && !rig.c->shown("verify") && rig.c->text("who").contains("build-04")));
        UPDRAFT_COMPARE(QuickLook::unnamed(rig.c->w()), QString());
        rig.type(Shells::kWindows ? "echo rea^dy" : "echo rea''dy");
        REQUIRE_MESSAGE(rig.shows("ready"), qPrintable(rig.pane()->screenText()));
        UPDRAFT_TRY(rig.c->text("stats").contains("minutes left"), 5000);
        QuickLook::snapBoth(rig.c->w(), "session-2-terminal-live");
        rig.type("exit 3");
        UPDRAFT_TRY(!rig.desk()->live(), 10000);
        UPDRAFT_COMPARE(rig.c->text("note"), QString("The shell ended with code 3."));
        REQUIRE((rig.c->shown("again") && !rig.c->shown("end") && !rig.c->shown("paste") && rig.c->shown("copy")));
        REQUIRE(rig.pane()->screenText().contains("exit 3")); // what it showed is still there
        QuickLook::snapBoth(rig.c->w(), "session-3-terminal-ended");
        UPDRAFT_TRY(rig.history().find("the shell ended with code 3") != std::string::npos, 5000);
        REQUIRE_MESSAGE(rig.history().find("Alex from IT opened one") != std::string::npos, rig.history());
        UPDRAFT_TRY_COMPARE(told.size(), 2, 5000);
        UPDRAFT_COMPARE(told[0][1].toString(), QString("Alex from IT opened a terminal on this computer"));
        UPDRAFT_COMPARE(told[1][1].toString(), QString("The terminal of Alex from IT has ended"));
        REQUIRE(rig.c->click("again"));
        REQUIRE((!rig.c->shown("again") && QuickLook::enabled(rig.c->w(), "start")));
        rig.start(); // and once more
        REQUIRE(rig.c->click("end"));
        rig.c->answer(false);
        REQUIRE(rig.desk()->live());
        REQUIRE(rig.c->click("end"));
        rig.c->answer(true);
        UPDRAFT_TRY(!rig.desk()->live(), 5000);
        UPDRAFT_COMPARE(rig.c->text("note"), TerminalDesk::reasonText("ended-by-viewer"));
    }

    void aMachineNobodyVouchedForIsComparedBeforeTheShellStarts()
    {
        TerminalQuickRig rig(true, false);

        REQUIRE(rig.c->click("start"));
        UPDRAFT_TRY(rig.c->shown("verify"), 15000);

        const QString print = QString::fromStdString(KeyFingerprint::of(rig.key()));

        REQUIRE_MESSAGE(rig.c->text("verifyText").contains(print), qPrintable(rig.c->text("verifyText")));
        REQUIRE(rig.c->text("verifyText").startsWith("Nobody has vouched for this machine."));
        test::Wait::wait(2500); // the machine's answer to the command is in by now
        REQUIRE((!rig.desk()->live() && rig.c->shown("verify")));
        UPDRAFT_COMPARE(QuickLook::unnamed(rig.c->w()), QString());
        QuickLook::snapBoth(rig.c->w(), "session-4-terminal-compare");
        REQUIRE(rig.c->click("differ"));
        UPDRAFT_COMPARE(rig.c->text("problemText"), TerminalDesk::reasonText("codes-differ"));
        REQUIRE(!rig.c->vouched());
        UPDRAFT_TRY(rig.history().find("did not start") != std::string::npos, 10000);
        REQUIRE(rig.c->click("start"));
        UPDRAFT_TRY(rig.c->shown("verify"), 15000);
        REQUIRE(rig.c->click("match"));
        UPDRAFT_TRY(rig.desk()->live(), 10000);
        REQUIRE(!rig.c->shown("verify"));
        UPDRAFT_TRY(rig.c->vouched(), 5000); // and nobody else has to compare it
    }

    // Another key than the one somebody vouched for: nothing is asked of it, and there is no way around that here.
    void aMachineWithAnotherKeyIsNotAsked()
    {
        TerminalQuickRig rig;

        rig.poll.stop();
        test::TestMachines::swapKey(*rig.server, rig.c->machine.toStdString(),
                                    base::Crypto::generateKeyPair().publicKey);
        REQUIRE(rig.c->click("start"));
        UPDRAFT_TRY(rig.c->shown("problemText"), 15000);
        REQUIRE_MESSAGE(rig.c->problem().contains("does not follow from the one"), qPrintable(rig.c->problem()));
        QuickLook::snapBoth(rig.c->w(), "session-5-terminal-changed-key");
        REQUIRE((!rig.desk()->asking() && !rig.desk()->inSession() && !rig.c->shown("verify")));
        rig.c->client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(rig.c->client.commands().size(), qsizetype(0));
    }

    void theOwnersNoIsShown()
    {
        TerminalQuickRig rig(false);

        REQUIRE(rig.c->click("start"));
        UPDRAFT_TRY(rig.c->problem() == TerminalDesk::reasonText("terminal-off"), 15000);
        REQUIRE(QuickLook::enabled(rig.c->w(), "start"));
    }

    // Each field says what is wrong with it as it is edited, and the button says why it is off.
    void theFormIsCheckedAsItIsEdited()
    {
        TerminalQuickRig rig(true, true, false);
        QQuickWindow* window = rig.c->w();

        REQUIRE((!QuickLook::enabled(window, "start") && rig.c->text("whyNotStart") == "Choose the approval key."));

        const QString file = QString::fromStdString(rig.dir.filePath("publisher.key"));

        REQUIRE(base::Fs::writeFileAtomic(file.toStdString(), base::Crypto::toBase64(rig.me.who.pair.secretKey),
                                          base::Fs::Access::Private));
        rig.desk()->key()->use(file);
        REQUIRE(QuickLook::enabled(window, "start"));

        for (const char* bad : { "0", "x", "99999999" })
        {
            rig.c->write("minutes", bad);
            REQUIRE_MESSAGE((!rig.desk()->minutesProblem().isEmpty() && !QuickLook::enabled(window, "start")), bad);
        }

        QuickLook::snapBoth(window, "session-6-terminal-problem");
        rig.c->write("minutes", "100000"); // no limit for who has the right; the field says that it takes one
        REQUIRE((rig.desk()->minutesProblem().isEmpty() && rig.desk()->minutesHint().contains("unlimited-time")));
        rig.c->write("minutes", "20");
        rig.c->write("wait", "1441");
        UPDRAFT_COMPARE(rig.desk()->waitProblem(), QString("1 to 1440 minutes."));
        rig.c->write("wait", "10");
        REQUIRE((rig.desk()->whyNot().isEmpty() && QuickLook::enabled(window, "start")));
        rig.start();
        UPDRAFT_COMPARE(rig.c->settings.value("desk/minutes").toInt(), 20);
        UPDRAFT_COMPARE(rig.c->settings.value("desk/keyfile").toString(), file);
    }

    // Saved in Settings while this window was open: it is used as soon as the window is looked at again.
    void aKeySavedMeanwhileIsUsed()
    {
        TerminalQuickRig rig(true, true, false);

        REQUIRE((!QuickLook::enabled(rig.c->w(), "start") && rig.c->shown("keyName")));

        std::string why;

        REQUIRE_MESSAGE(keys::KeyRing::shared().add(rig.me.who.pair.secretKey, &why), why);
        rig.c->console->show();
        UPDRAFT_TRY(!rig.c->w()->isActive(), 5000);
        rig.c->w()->requestActivate();
        UPDRAFT_TRY(rig.desk()->key()->saved(), 5000);
        UPDRAFT_COMPARE(rig.desk()->whyNot(), QString());
        REQUIRE((QuickLook::enabled(rig.c->w(), "start") && !rig.c->shown("keyName"))); // and nobody is asked about it
    }

    void aRoleThatMayNotIsHeldBack()
    {
        TerminalQuickRig rig;
        fleet_client::Session viewer;
        viewer.user = "vic";
        viewer.role = "viewer";
        fleet_ui::RoleGate* gate = rig.c->core.session()->gate();

        gate->setSession(viewer);
        UPDRAFT_COMPARE(rig.desk()->whyNot(), gate->why("operator"));
        rig.desk()->start();
        REQUIRE((!rig.desk()->asking() && !rig.desk()->inSession()));
        rig.c->core.openDesktop(rig.c->machine, rig.c->name);
        REQUIRE(!rig.c->sessions()->window(fleet::CommandAction::Desktop, rig.c->machine));
        viewer.role = "operator";
        gate->setSession(viewer);
        UPDRAFT_COMPARE(rig.desk()->whyNot(), QString());
    }

    void keysReachTheMachineAndComeBack()
    {
        TerminalQuickRig rig;

        rig.start();
        rig.type(Shells::kWindows ? "echo rea^dy" : "echo rea''dy");
        REQUIRE(rig.shows("ready")); // a shell that is still starting ends at Ctrl+C

        Typed typed(rig);

        rig.press(Qt::Key_Tab);
        rig.press(Qt::Key_Escape);
        rig.press(Qt::Key_C, kCtrl);
        rig.press(Qt::Key_Up);
        UPDRAFT_COMPARE(typed.bytes, QByteArray("\t\x1b\x03\x1b[A"));
        REQUIRE((rig.item()->hasActiveFocus() && rig.c->text("hint").startsWith("Your keyboard goes to build-04")));
        rig.press(Qt::Key_Escape, kCtrl | Qt::AltModifier | Qt::ShiftModifier);
        REQUIRE(!rig.item()->hasActiveFocus());
        UPDRAFT_COMPARE(typed.bytes.size(), 6);
        REQUIRE(rig.c->text("hint").startsWith("Click the terminal"));
        REQUIRE(rig.c->click("terminal"));
        REQUIRE(rig.item()->hasActiveFocus());
    }

    // Only this program's own clipboard is touched: the suite runs without a real one.
    void copyAndPaste()
    {
        if (QGuiApplication::platformName() != u"offscreen")
        {
            UPDRAFT_SKIP("would use the real clipboard");
        }

        TerminalQuickRig rig;

        rig.start();
        rig.type("echo one two");
        REQUIRE(rig.shows("one two"));
        rig.pane()->selectAll();
        rig.press(Qt::Key_C, kClipboard);
        REQUIRE(QGuiApplication::clipboard()->text().contains("echo one two"));

        Typed typed(rig);

        QGuiApplication::clipboard()->setText("harmless");
        rig.press(Qt::Key_V, kClipboard);
        UPDRAFT_COMPARE(typed.bytes, QByteArray("harmless"));
        typed.bytes.clear();
        QGuiApplication::clipboard()->setText("echo a\nrm nothing\n");
        REQUIRE(rig.c->click("paste")); // the button takes no keyboard away
        REQUIRE((rig.c->shown("pasteBar") && typed.bytes.isEmpty()));
        REQUIRE(QuickLook::item(rig.c->w(), "pasteCancel")->hasActiveFocus());
        UPDRAFT_COMPARE(QuickLook::unnamed(rig.c->w()), QString());
        QuickLook::snapBoth(rig.c->w(), "session-7-terminal-paste");
        rig.press(Qt::Key_Return); // Cancel has the keyboard
        REQUIRE((!rig.c->shown("pasteBar") && typed.bytes.isEmpty() && rig.item()->hasActiveFocus()));
        rig.press(Qt::Key_V, kClipboard);
        REQUIRE(rig.c->click("pasteAnyway"));
        REQUIRE_MESSAGE(typed.bytes.contains("echo a\rrm nothing\r"), typed.bytes.constData());

        // a program that asks for the clipboard, or to set it, gets nowhere
        QGuiApplication::clipboard()->setText("mine");
        rig.pane()->write("\x1b]52;c;ZXZpbA==\x07\x1b]52;c;?\x07");
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), QString("mine"));
    }

    // The machine's name stays first, and what a program sends is text, with what can't be seen made visible.
    void aProgramsTitleIsOnlyText()
    {
        TerminalQuickRig rig;

        rig.start();
        rig.pane()->write("\x1b]0;<b>other</b> \xE2\x80\xAEgnp\x07");
        UPDRAFT_TRY(rig.c->w()->title().contains("other"), 3000);
        REQUIRE_MESSAGE(rig.c->w()->title().startsWith("build-04 - Terminal - <b>other</b>"),
                        qPrintable(rig.c->w()->title()));
        REQUIRE(!rig.c->w()->title().contains(QChar(0x202E)));
    }

    void aFloodLeavesTheWindowUsable()
    {
        if (Shells::kWindows)
        {
            UPDRAFT_SKIP("no program there that only floods");
        }

        TerminalQuickRig rig;

        rig.start();
        rig.type("yes flood");
        UPDRAFT_TRY(rig.pane()->screen().firstLine() > 20000, 20000);
        rig.press(Qt::Key_C, kCtrl);
        rig.type("echo ca''lm");
        REQUIRE(rig.shows("calm", 5000));
        rig.pane()->setTop(rig.pane()->maxTop() - 100); // reading back stays where it is while more comes

        const auto line = rig.pane()->screen().firstLine() + rig.pane()->top();

        rig.pane()->write("more\r\nmore\r\nmore\r\n");
        UPDRAFT_COMPARE(rig.pane()->screen().firstLine() + rig.pane()->top(), line);
    }

    void aLiveOneIsNotClosedWithoutAQuestion()
    {
        TerminalQuickRig rig;

        UPDRAFT_COMPARE(rig.c->sessions()->window(fleet::CommandAction::Desktop, rig.c->machine), nullptr);
        rig.start();

        QQuickWindow* window = rig.c->w();

        rig.c->open(); // asked for again: the same window
        REQUIRE(rig.c->w() == window);
        REQUIRE(!window->close());
        UPDRAFT_COMPARE(rig.desk()->sure()->title(), QString("End the session?"));
        QuickLook::snapBoth(window, "session-8-terminal-end");
        rig.c->answer(false);
        REQUIRE((window->isVisible() && rig.desk()->live()));
        REQUIRE(!window->close());
        rig.c->answer(true);
        UPDRAFT_TRY(rig.c->w() == nullptr, 3000);
        UPDRAFT_TRY(rig.history().find("ended") != std::string::npos, 15000);
        rig.c->open(); // one that is not live goes at once
        REQUIRE(rig.c->w()->close());
        UPDRAFT_TRY(rig.c->w() == nullptr, 3000);
    }

    // From the machine's page, as a person gets there.
    void theMachinesPageOpensIt()
    {
        TerminalQuickRig rig;

        rig.c->w()->close();
        UPDRAFT_TRY(rig.c->w() == nullptr, 3000);

        const std::string report =
            R"({"reports":[{"type":"state","machine":")" + rig.c->machine.toStdString() +
            R"(","platform":"macos-arm64","agent":"1.2.0","products":[{"product":"acme-app","installed":"1.0.0","channel":"stable","install_mode":"auto"}]}]})";

        test::TestMachines::report(*rig.server, rig.c->machine.toStdString(), *base::Json::parse(report));
        rig.c->client.refresh();
        UPDRAFT_TRY(!rig.c->client.machines().isEmpty(), 10000);
        UPDRAFT_COMPARE(int(rig.c->client.machines().size()), 1);
        rig.c->console->show();
        rig.c->console->desk()->openMachine(rig.c->machine);
        UPDRAFT_TRY(QuickLook::item(rig.c->console->window(), "terminal") != nullptr, 5000);
        REQUIRE(QuickLook::click(rig.c->console->window(), "terminal"));
        UPDRAFT_TRY(rig.c->w() && rig.c->w()->isVisible(), 3000);
        rig.c->console->desk()->machines()->desktop();
        REQUIRE(rig.c->sessions()->window(fleet::CommandAction::Desktop, rig.c->machine));
    }
};

UPDRAFT_CASE(TstTerminalQuick, fromAskingToTheShellsEnd)
UPDRAFT_CASE(TstTerminalQuick, aMachineNobodyVouchedForIsComparedBeforeTheShellStarts)
UPDRAFT_CASE(TstTerminalQuick, aMachineWithAnotherKeyIsNotAsked)
UPDRAFT_CASE(TstTerminalQuick, theOwnersNoIsShown)
UPDRAFT_CASE(TstTerminalQuick, theFormIsCheckedAsItIsEdited)
UPDRAFT_CASE(TstTerminalQuick, aKeySavedMeanwhileIsUsed)
UPDRAFT_CASE(TstTerminalQuick, aRoleThatMayNotIsHeldBack)
UPDRAFT_CASE(TstTerminalQuick, keysReachTheMachineAndComeBack)
UPDRAFT_CASE(TstTerminalQuick, copyAndPaste)
UPDRAFT_CASE(TstTerminalQuick, aProgramsTitleIsOnlyText)
UPDRAFT_CASE(TstTerminalQuick, aFloodLeavesTheWindowUsable)
UPDRAFT_CASE(TstTerminalQuick, aLiveOneIsNotClosedWithoutAQuestion)
UPDRAFT_CASE(TstTerminalQuick, theMachinesPageOpensIt)
