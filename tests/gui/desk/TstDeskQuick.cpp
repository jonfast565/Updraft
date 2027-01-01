// The Qt Quick console's screen sharing, end to end with real parts and a made-up screen: the fleet server with its
// relay, an agent with its owner's settings, and the tray app's consent and banner. No real screen, mouse or keyboard
// is touched. UPDRAFT_SCREENSHOTS=<dir> saves the windows in light and dark mode.
#include "Borrowed.h"
#include "DeskQuickSink.h"
#include "Rig.h"
#include "support/Fetch.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/desk/TestDesktop.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/RelayTicket.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signature.h"
#include "updraft/session_ui/DeskItem.h"
#include "updraft/session_ui/DeskReasons.h"
#include "updraft/session_ui/DesktopDesk.h"
#include "updraft/ui/DeskController.h"
#include "updraft/ui/QuitSignals.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui/WindowPlatform.h"

#include <QTimer>
#ifndef _WIN32
#include <csignal>
#endif

using namespace updraft;
using desk::TestDesktop;
using fleet_ui::DeskReasons;
using fleet_ui::DesktopDesk;
using fleet_ui::MacroForm;
using test::QuickLook;

namespace
{

const char* const kAll = R"({"enabled":true,"control":true,"macros":true})";

fleet::Macro macro(const std::string& json)
{
    std::string why;
    const auto parsedMacro = fleet::Macro::parse(json, &why);

    REQUIRE_MESSAGE(parsedMacro, why);
    return *parsedMacro;
}

}

class TstDeskQuick
{
public:
    void cleanup() { keys::KeyRing::use(nullptr); }

    // What it lacks may be installed while the app runs, so the app looks again.
    void aDesktopThatIsPreparedLater()
    {
        Rig rig(kAll, true, true, true, false);

        const QString tip = "Prepare a Linux desktop for remote control";

        REQUIRE(DeskReasons::text("view-unsupported").contains(tip));

        // The machine says so by itself: the server turns the request away, or the button is off already.
        const std::string machine = rig.agent->engine().machineId();

        const auto lacks = [&]
        {
            const auto answer = test::Fetch::run(
                "GET", "http://127.0.0.1:" + std::to_string(rig.server->port()) + "/admin/machines/" + machine,
                test::TestAdmin::kToken, "");
            const auto parsed = base::Json::parse(answer.body);

            return parsed && (*parsed)["lacks"].contains("desktop");
        };

        UPDRAFT_TRY(lacks(), 10000);

        if (rig.desk()->whyNot().isEmpty())
        {
            rig.ask();
            UPDRAFT_TRY(rig.desk()->problem().contains(tip), 10000);
        }
        else
        {
            REQUIRE(rig.desk()->whyNot().contains(tip));
        }

        REQUIRE(!rig.tray->consent());
        rig.prepared = true;
        UPDRAFT_TRY(!lacks(), 10000);
        UPDRAFT_TRY(rig.desk()->whyNot().isEmpty(), 10000);
        rig.live(true);
    }

    // Windows takes Ctrl+Alt+Del from nobody but a service, so only where the agent's helper runs there is a button for
    // it.
    void theKeysOnlyAServiceMayPress()
    {
        const auto shown = [](Rig& r)
        {
            return QuickLook::item(r.c->w(), "attention") && QuickLook::item(r.c->w(), "attention")->isVisible();
        };

        for (const bool helper : { false, true })
        {
            Borrowed::called = helper ? "windows-system" : "";

            Rig rig(kAll);

            rig.ask();
            rig.consent(true);
            UPDRAFT_TRY(rig.desk()->live() && rig.pane()->hasPicture(), 10000);
            REQUIRE(!shown(rig)); // not for somebody who only looks
            rig.take();
            UPDRAFT_COMPARE(shown(rig), helper);

            if (!helper)
            {
                continue;
            }

            UPDRAFT_COMPARE(QuickLook::unnamed(rig.c->w()), QString());
            QuickLook::snapBoth(rig.c->w(), "session-28-desktop-attention");
            REQUIRE(rig.c->click("attention"));

            const auto pressed = [&](std::uint16_t usage)
            {
                const auto all = rig.screen.injected();

                const auto matches = [&](const auto& i)
                {
                    return i.event.kind == desk::InputEvent::Kind::Key && i.event.usage == usage && i.event.down;
                };

                return std::ranges::any_of(all, matches);
            };

            UPDRAFT_TRY(pressed(0xE0) && pressed(0xE2) && pressed(0x4C), 5000);
        }

        Borrowed::called.clear();
    }

    void aControlSessionFromAskingToEnd()
    {
        Rig rig(kAll);
        QQuickWindow* window = rig.c->w();

        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "session-20-desktop-ask");
        rig.ask();
        UPDRAFT_TRY(rig.tray->consent() != nullptr, 10000);
        UPDRAFT_COMPARE(rig.tray->consent()->question(), QString("Share this screen?"));
        REQUIRE_MESSAGE(rig.tray->consent()
                            ->points()
                            .join(QLatin1Char('\n'))
                            .startsWith("From Alex from IT, whose key was checked"),
                        qPrintable(rig.tray->consent()->points().join(QLatin1Char('\n'))));
        test::Wait::wait(50);
        REQUIRE(QuickLook::item(rig.tray->consent()->window(), "deny")->hasActiveFocus());
        UPDRAFT_COMPARE(QuickLook::unnamed(rig.tray->consent()->window()), QString());
        QuickLook::snapBoth(rig.tray->consent()->window(), "desk-1-consent");
        REQUIRE(!rig.screen.capturing()); // nothing before the person said yes
        UPDRAFT_TRY(rig.pane()->text().contains("Waiting for"),
                    5000); // the machine may ask before this console has joined
        rig.consent(true);
        UPDRAFT_TRY(rig.desk()->live() && rig.pane()->hasPicture(), 10000);
        UPDRAFT_TRY(rig.tray->banner() && rig.tray->banner()->text() == "Alex from IT sees this screen", 5000);
        REQUIRE((!rig.desk()->capturing() && rig.c->text("hint").startsWith("You see the screen. Take control")));
        UPDRAFT_COMPARE(rig.c->text("control"), QString("Take control"));
        rig.clickScreen();
        rig.key(Qt::Key_A);
        test::Wait::wait(300);
        REQUIRE(rig.screen.injected().empty());
        QuickLook::snapBoth(window, "session-20-desktop-seeing");
        rig.take();
        UPDRAFT_COMPARE(rig.c->text("control"), QString("Give back control"));
        UPDRAFT_TRY(rig.tray->banner()->text().startsWith("Alex from IT sees and controls this screen"), 5000);
        UPDRAFT_COMPARE(rig.c->text("code"), rig.tray->banner()->code());
        UPDRAFT_COMPARE(rig.desk()->displays().size(), 2);
        UPDRAFT_COMPARE(QuickLook::unnamed(rig.tray->banner()->window()), QString());
        rig.tray->banner()->window()->hide(); // whatever hides it, it comes back
        UPDRAFT_TRY(rig.tray->banner()->isVisible(), 3000);
        QuickLook::snapBoth(rig.tray->banner()->window(), "desk-2-banner");
        window->requestActivate();
        UPDRAFT_TRY(rig.item()->hasActiveFocus() && rig.desk()->capturing(), 3000);
        REQUIRE(rig.c->text("hint").startsWith("Your keyboard goes to Studio Mac"));

        rig.clickScreen();
        rig.key(Qt::Key_A);

        const auto has = [&](const std::function<bool(const desk::InputEvent&)>& f)
        {
            for (const auto& i : rig.screen.injected())
            {
                if (f(i.event))
                {
                    return true;
                }
            }

            return false;
        };

        const auto list = [](const auto& e)
        {
            return e.kind == desk::InputEvent::Kind::Key && e.usage == 0x04 && !e.down;
        };

        UPDRAFT_TRY(has(list), 5000);

        const auto isMoveToMiddle = [](const auto& e)
        {
            return e.kind == desk::InputEvent::Kind::Move && std::abs(e.x - 0.5) < 0.01 && std::abs(e.y - 0.5) < 0.01;
        };

        REQUIRE(has(isMoveToMiddle));

        const auto isButtonDown = [](const auto& e)
        {
            return e.kind == desk::InputEvent::Kind::Button && e.down;
        };

        REQUIRE(has(isButtonDown));
        UPDRAFT_TRY(rig.c->text("stats").contains("fps"), 5000);
        rig.desk()->macro()->load(
            macro(R"({"name":"Save","steps":[{"key":"ctrl+s"},{"wait":300},{"text":"licence"}]})"));
        REQUIRE(rig.c->click("macrosTool"));
        REQUIRE(rig.c->text("macroLength").startsWith("3 steps"));
        rig.desk()->macro()->setChosen(rig.desk()->macro()->steps()->rows()[0].value("key").toString());
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        test::Wait::wait(1200);
        QuickLook::snapBoth(window, "session-21-desktop-live");

        rig.item()->forceActiveFocus();
        QTest::keyPress(window, Qt::Key_Shift);
        UPDRAFT_TRY(!rig.screen.holdsNothing(), 3000);
        REQUIRE(QuickLook::click(rig.tray->banner()->window(), "end")); // the person has the last word
        UPDRAFT_TRY(!rig.desk()->live(), 5000);
        REQUIRE((rig.screen.holdsNothing() && !rig.screen.capturing()));
        UPDRAFT_TRY(rig.tray->banner() == nullptr, 5000);
        UPDRAFT_COMPARE(rig.c->text("problemText"), DeskReasons::text("ended-here"));
        UPDRAFT_TRY(rig.history().find("someone at this machine ended it") != std::string::npos, 5000);

        const std::string history = rig.history();

        REQUIRE_MESSAGE(history.find("Alex from IT: took control") != std::string::npos, history);
        REQUIRE_MESSAGE(history.find("Alex from IT: started (see and control this screen), allowed at this machine") !=
                            std::string::npos,
                        history);
        UPDRAFT_TRY(rig.sink.bodies.filter("ended").size() == 1, 5000);
        UPDRAFT_COMPARE(rig.sink.bodies.filter("started").size(), 1);
    }

    // While somebody controls it, the mouse and keyboard there wait; both sides see that, and each has a way to end it.
    void theirMouseAndKeyboardWait()
    {
        Rig rig(kAll);
        QQuickWindow* window = rig.c->w();

        rig.ask();
        UPDRAFT_TRY(rig.tray->consent() != nullptr, 10000);
        REQUIRE((rig.tray->consent()->points().join(QLatin1Char('\n')).contains("Esc three times") &&
                 rig.tray->consent()->points().join(QLatin1Char('\n')).contains("lock yours")));
        rig.consent(true);
        UPDRAFT_TRY(rig.desk()->live() && rig.pane()->hasPicture(), 10000);
        REQUIRE((!rig.c->shown("hold") && rig.screen.useLocally())); // they only look so far
        rig.take();
        UPDRAFT_TRY(rig.c->shown("hold") && rig.c->text("hold") == "Unlock their input", 10000);
        REQUIRE(!rig.screen.useLocally());
        UPDRAFT_TRY(
            rig.tray->banner() &&
                rig.tray->banner()->text() ==
                    "Alex from IT sees and controls this screen. Your mouse and keyboard are locked. Press Esc three times to end it.",
            5000);
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "session-29-desktop-hold");
        QuickLook::snapBoth(rig.tray->banner()->window(), "desk-2-banner-hold");
        REQUIRE(rig.c->click("hold"));
        UPDRAFT_TRY(rig.c->text("hold") == "Lock their input" && rig.screen.useLocally(), 5000);
        UPDRAFT_TRY(rig.tray->banner()->text() == "Alex from IT sees and controls this screen", 5000);
        REQUIRE(rig.c->click("hold"));
        UPDRAFT_TRY(!rig.screen.useLocally(), 5000);

        for (int i = 0; i < 3; ++i)
        {
            for (const bool down : { true, false })
            {
                rig.screen.pressLocally(0x29, down);
            }
        }

        REQUIRE(rig.screen.useLocally());
        UPDRAFT_TRY(!rig.desk()->live(), 5000);
        UPDRAFT_COMPARE(rig.c->text("problemText"), DeskReasons::text("ended-here"));
        REQUIRE(rig.screen.holdsNothing());

        Rig other(kAll); // a system that can't

        other.screen.cannotHold();
        other.ask();
        other.consent(true);
        UPDRAFT_TRY(other.desk()->live() && other.pane()->hasPicture(), 10000);
        other.take();
        UPDRAFT_TRY(other.c->shown("hold"), 10000);
        REQUIRE((!QuickLook::enabled(other.c->w(), "hold") && other.desk()->whyNotHold().contains("can't be locked")));
        UPDRAFT_COMPARE(other.tray->banner()->text(), QString("Alex from IT sees and controls this screen"));
    }

    void viewOnlyDeniedAndOwnersRefusal()
    {
        Rig rig(R"({"enabled":true})");

        rig.ask();
        UPDRAFT_TRY(rig.tray->consent() != nullptr, 10000);
        UPDRAFT_COMPARE(rig.tray->consent()->question(), QString("Share this screen?"));
        REQUIRE(!rig.tray->consent()->mayNarrow()); // it is all they may
        REQUIRE(!QuickLook::item(rig.tray->consent()->window(), "allowSeeing"));
        rig.consent(false);
        UPDRAFT_TRY(rig.c->problem() == DeskReasons::text("denied"), 15000);
        REQUIRE(rig.tray->banner() == nullptr);
        rig.live(true);
        REQUIRE((!QuickLook::enabled(rig.c->w(), "control") &&
                 rig.desk()->whyNotControl() == DeskReasons::text("control-off")));
        QuickLook::snapBoth(rig.c->w(), "session-27-desktop-only-seeing");
        rig.clickScreen();
        rig.key(Qt::Key_A);
        test::Wait::wait(200);
        REQUIRE(rig.screen.injected().empty());
        UPDRAFT_COMPARE(rig.c->text("hint"), DeskReasons::text("control-off"));
        REQUIRE(rig.c->click("macrosTool"));
        REQUIRE((!QuickLook::enabled(rig.c->w(), "play") && !QuickLook::enabled(rig.c->w(), "record")));
        UPDRAFT_COMPARE(rig.c->text("recordWhy"), DeskReasons::text("control-off"));
        REQUIRE(rig.c->click("end"));
        UPDRAFT_COMPARE(rig.desk()->sure()->title(), QString("End the session?"));
        rig.c->answer(true);
        UPDRAFT_TRY(rig.c->problem() == DeskReasons::text("ended-by-viewer"), 5000);
        UPDRAFT_TRY(rig.tray->banner() == nullptr, 5000);

        const std::string history = rig.history();

        REQUIRE_MESSAGE(history.find("it was refused at this machine") != std::string::npos, history);
    }

    // Each line from its button; the microphone only after a yes there, and off again from the banner.
    void soundFromTheToolbar()
    {
        Rig rig(R"({"enabled":true,"sound":true,"microphone":true})");
        using sound::SoundKind;
        QTimer time;

        const auto passes = [&rig]
        {
            rig.soundHere->pump();
            rig.soundThere->pump();
        };

        QObject::connect(&time, &QTimer::timeout, passes);
        time.start(10);
        rig.soundThere->setTone(SoundKind::Tap, 440);
        rig.ask();
        UPDRAFT_TRY(rig.tray->consent() != nullptr, 10000);
        REQUIRE(rig.tray->consent()->points().join(' ').contains("hear what it plays"));
        QuickLook::snapBoth(rig.tray->consent()->window(), "desk-6-consent-sound");
        rig.consent(true);
        UPDRAFT_TRY(rig.desk()->live() && rig.pane()->hasPicture(), 10000);

        auto* const machine = rig.desk()->machineSound();
        auto* const room = rig.desk()->roomSound();
        auto* const voice = rig.desk()->voice();

        UPDRAFT_TRY(machine->whyNot().isEmpty() && room->whyNot().isEmpty() && voice->whyNot().isEmpty(), 5000);
        REQUIRE((!machine->on() && !room->on() && !voice->on()));
        machine->toggle();
        voice->toggle();
        UPDRAFT_TRY(machine->on() && voice->on() && machine->level() > 0.05, 5000);
        UPDRAFT_TRY(rig.tray->banner()->text() == "Alex from IT sees this screen, hears what it plays, can talk to you",
                    5000);
        REQUIRE(!QuickLook::item(rig.tray->banner()->window(), "microphoneOff"));

        room->toggle();
        UPDRAFT_TRY(rig.tray->microphoneQuestion() != nullptr, 5000);
        UPDRAFT_COMPARE(rig.tray->microphoneQuestion()->question(), QString("Let them listen to your microphone?"));
        REQUIRE(!rig.tray->microphoneQuestion()->mayNarrow());
        UPDRAFT_COMPARE(QuickLook::unnamed(rig.tray->microphoneQuestion()->window()), QString());
        QuickLook::snapBoth(rig.tray->microphoneQuestion()->window(), "desk-7-microphone");
        REQUIRE(!rig.soundThere->runs(SoundKind::Listen));
        REQUIRE(QuickLook::click(rig.tray->microphoneQuestion()->window(), "deny"));

        // until the answer is here, the button takes the question back
        UPDRAFT_TRY(!rig.tray->microphoneQuestion() && room->text() == room->name(), 5000);

        room->toggle();
        UPDRAFT_TRY(rig.tray->microphoneQuestion() != nullptr, 5000);
        test::Wait::wait(50);
        REQUIRE(QuickLook::click(rig.tray->microphoneQuestion()->window(), "allow"));
        UPDRAFT_TRY(room->on() && rig.soundThere->runs(SoundKind::Listen), 5000);
        UPDRAFT_TRY(rig.tray->banner()->text().contains("listens to your microphone"), 5000);
        REQUIRE(!rig.c->text("hint").contains("said no"));
        QuickLook::snapBoth(rig.tray->banner()->window(), "desk-8-banner-sound");

        for (const char* const name : { "machineSound", "roomSound", "voice" })
        {
            REQUIRE_MESSAGE(QuickLook::item(rig.c->w(), name), name);
        }

        QuickLook::snapBoth(rig.c->w(), "session-28-desktop-sound");
        REQUIRE(QuickLook::click(rig.c->w(), "more"));
        test::Wait::wait(300);
        QuickLook::snapBoth(rig.c->w(), "session-29-desktop-volume");
        UPDRAFT_COMPARE(QuickLook::unnamed(rig.c->w()), QString());

        REQUIRE(QuickLook::click(rig.tray->banner()->window(), "microphoneOff"));
        UPDRAFT_TRY(!room->on() && !rig.soundThere->runs(SoundKind::Listen), 5000);
        UPDRAFT_TRY(!rig.tray->banner()->text().contains("microphone"), 5000);
        rig.tray->banner()->window()->close(); // as End
        UPDRAFT_TRY(rig.tray->banner() == nullptr, 5000);
        UPDRAFT_TRY(!rig.soundThere->runs(SoundKind::Tap) && !rig.soundThere->runs(SoundKind::Play) &&
                        !rig.soundHere->runs(SoundKind::Listen),
                    5000);
        UPDRAFT_TRY(rig.history().find("listened to its microphone for") != std::string::npos, 5000);
    }

    // Once at the start, and then as often as they like; whoever sits there sees each change.
    void controlIsTakenAndGivenBack()
    {
        Rig rig(kAll);

        rig.live(true);
        QTest::keyPress(rig.c->w(), Qt::Key_Shift);
        UPDRAFT_TRY(!rig.screen.holdsNothing() && !rig.screen.useLocally(), 5000);
        REQUIRE(rig.c->click("control"));
        UPDRAFT_TRY(!rig.desk()->acts() && rig.screen.holdsNothing() && rig.screen.useLocally(), 5000);
        UPDRAFT_TRY(rig.tray->banner()->text() == "Alex from IT sees this screen", 5000);
        REQUIRE((!rig.c->shown("hold") && !rig.desk()->capturing()));

        const std::size_t before = rig.screen.injected().size();

        rig.clickScreen();
        rig.key(Qt::Key_A);
        test::Wait::wait(300);
        UPDRAFT_COMPARE(rig.screen.injected().size(), before);
        rig.take();
        REQUIRE(rig.tray->consent() == nullptr); // no second question
        rig.key(Qt::Key_A);
        UPDRAFT_TRY(rig.screen.injected().size() > before, 5000);
        UPDRAFT_TRY(rig.history().find("gave control back") != std::string::npos, 5000);
    }

    void thePersonThereAllowsOnlySeeing()
    {
        Rig rig(kAll);

        rig.ask();
        rig.consent("allowSeeing");
        UPDRAFT_TRY(rig.desk()->live() && rig.pane()->hasPicture(), 10000);
        REQUIRE(!QuickLook::enabled(rig.c->w(), "control"));
        UPDRAFT_COMPARE(rig.desk()->whyNotControl(), DeskReasons::text("only-see"));
        rig.desk()->toggleControl();
        rig.clickScreen();
        rig.key(Qt::Key_A);
        test::Wait::wait(300);
        REQUIRE((rig.screen.injected().empty() && rig.screen.useLocally()));
        UPDRAFT_COMPARE(rig.tray->banner()->text(), QString("Alex from IT sees this screen"));
        UPDRAFT_TRY(rig.history().find("started (see this screen)") != std::string::npos, 5000);
    }

    void aMachineWithAnotherKeyIsNotAsked()
    {
        Rig rig(R"({"enabled":true,"ask":false})");

        rig.poll.stop();
        test::TestMachines::swapKey(*rig.server, rig.c->machine.toStdString(),
                                    base::Crypto::generateKeyPair().publicKey);
        rig.ask();
        UPDRAFT_TRY(rig.c->shown("problemText"), 15000);
        REQUIRE_MESSAGE(rig.c->problem().contains("does not follow from the one"), qPrintable(rig.c->problem()));
        REQUIRE((!rig.c->shown("verify") && !rig.pane()->hasPicture() && rig.tray->consent() == nullptr &&
                 rig.tray->banner() == nullptr));
    }

    // Not to ask is the owner's choice; it is written down.
    void withoutAskingIsWrittenDown()
    {
        Rig rig(R"({"enabled":true,"ask":false})");

        rig.ask();
        UPDRAFT_TRY(rig.desk()->live(), 15000);
        REQUIRE((rig.tray->consent() == nullptr && !rig.c->shown("verify")));
        UPDRAFT_TRY(rig.tray->banner() && rig.tray->banner()->isVisible(), 3000); // up even without asking
        UPDRAFT_TRY(rig.history().find("without asking") != std::string::npos, 5000);
    }

    // Without a session: reviewed and signed in this window, then asked about at the machine.
    void aSentMacroAsksPausesAndEnds()
    {
        Rig rig(kAll);

        REQUIRE(rig.c->click("macros"));
        REQUIRE((!QuickLook::enabled(rig.c->w(), "sendMacro") && rig.c->text("sendMacroWhy").startsWith("Add a step")));
        rig.desk()->macro()->load(macro(
            R"({"name":"Fill in the form","steps":[{"press":"shift"},{"wait":1500},{"release":"shift"},{"text":"hunter2"}]})"));
        REQUIRE(rig.c->click("sendMacro"));
        test::Wait::wait(250);
        REQUIRE_MESSAGE(rig.c->text("approveSummary").startsWith("Plays “Fill in the form” on Studio Mac"),
                        qPrintable(rig.c->text("approveSummary")));
        REQUIRE(
            !QuickLook::item(rig.c->console->window(), "approveSummary")); // here, and not in the console's own window
        QuickLook::snapBoth(rig.c->w(), "session-22-macro-send");
        REQUIRE(rig.c->click("yes"));
        UPDRAFT_TRY(rig.tray->consent() != nullptr, 10000);
        UPDRAFT_COMPARE(rig.tray->consent()->question(), QString("Run the macro “Fill in the form”?"));
        QuickLook::snapBoth(rig.tray->consent()->window(), "desk-3-consent-macro");
        REQUIRE(rig.screen.injected().empty());
        rig.consent(true);
        UPDRAFT_TRY(!rig.screen.injected().empty(), 5000);
        REQUIRE(rig.tray->banner()->isVisible());
        test::Wait::wait(400);
        rig.screen.useLocally();
        UPDRAFT_TRY(rig.tray->banner()->paused(), 3000);
        REQUIRE(rig.screen.holdsNothing());
        QuickLook::snapBoth(rig.tray->banner()->window(), "desk-4-banner-paused");
        rig.tray->banner()->window()->setProperty("still",
                                                  1e9); // a click meant for End, where Continue has just appeared
        REQUIRE(QuickLook::click(rig.tray->banner()->window(), "continue"));
        test::Wait::wait(1000);
        REQUIRE((rig.tray->banner() && rig.tray->banner()->paused()));
        rig.tray->banner()->window()->setProperty("still", 0);
        REQUIRE(QuickLook::click(rig.tray->banner()->window(), "continue"));
        UPDRAFT_TRY(rig.tray->banner() == nullptr, 10000);
        UPDRAFT_TRY(rig.history().find("4 of 4 steps") != std::string::npos, 5000);

        const std::string history = rig.history();

        REQUIRE_MESSAGE(history.find("typed 7 characters") != std::string::npos, history);
        REQUIRE((history.find("hunter2") == std::string::npos && rig.screen.holdsNothing() &&
                 rig.sink.bodies.filter("hunter2").isEmpty()));
    }

    // Step by step, with no file and no session, in the smallest window.
    void aMacroIsMadeByHand()
    {
        Rig rig(kAll);
        QQuickWindow* window = rig.c->w();

        window->resize(window->minimumSize());
        REQUIRE(rig.c->click("macros"));

        const auto add = [&](int kind)
        {
            REQUIRE(rig.c->click("stepAdd"));
            REQUIRE(QuickLook::click(window, "addKind" + QString::number(kind)));
            UPDRAFT_COMPARE(rig.desk()->macro()->kind(), kind);
        };

        rig.c->write("macroName", "By hand");
        add(MacroForm::Drag);
        rig.c->write("number-toX", "101");
        REQUIRE(rig.desk()->macro()->whyNot().startsWith("Step 1"));
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "session-25-macro-by-hand");
        rig.c->write("number-toX", "62.5");
        UPDRAFT_COMPARE(QuickLook::item(window, "number-toX")->property("text").toString(), QString("62.5"));
        add(MacroForm::Key);
        REQUIRE(rig.c->click("hearKey"));
        QTest::keyPress(window, Qt::Key_Shift, Qt::ShiftModifier);
        QTest::keyClick(window, Qt::Key_F5, Qt::ShiftModifier);
        QuickLook::settle();
        UPDRAFT_COMPARE(rig.desk()->macro()->keyText(), QString("Shift+F5"));
        add(MacroForm::Text);
        rig.c->write("stepText", "abc");
        REQUIRE(rig.c->click("stepUp"));
        UPDRAFT_COMPARE(rig.desk()->macro()->steps()->rows()[1].value("words").toString(), QString("abc"));

        const auto macro = rig.desk()->macro()->macro();

        REQUIRE((macro && macro->name == "By hand" && macro->steps.size() == 3 && macro->steps[0].toX == 0.625 &&
                 macro->steps[1].text == "abc"));
        REQUIRE(QuickLook::enabled(window, "sendMacro"));
        QuickLook::snapBoth(window, "session-26-macro-text");
        REQUIRE(rig.c->click("step1")); // a click on a row chooses it
        UPDRAFT_COMPARE(rig.desk()->macro()->kind(), int(MacroForm::Drag));
    }

    void recordingFillsTheListAndPlays()
    {
        Rig rig(kAll);

        rig.live(true);
        REQUIRE(rig.c->click("macrosTool"));
        UPDRAFT_COMPARE(rig.c->text("record"), QString("Record"));
        REQUIRE(rig.c->click("record"));
        UPDRAFT_TRY(rig.item()->hasActiveFocus(), 3000);
        REQUIRE(!QuickLook::enabled(rig.c->w(), "play"));
        rig.clickScreen();
        rig.key(Qt::Key_B);
        REQUIRE(rig.c->click("record"));

        MacroForm* form = rig.desk()->macro();
        QStringList what;

        for (const auto& row : form->steps()->rows())
        {
            what << row.value("what").toString() + ' ' + row.value("words").toString();
        }

        REQUIRE_MESSAGE((!what.filter("Click Left").isEmpty() && !what.filter("Key B").isEmpty()),
                        qPrintable(what.join('|')));
        REQUIRE(rig.c->text("macroNote").contains("do not keep passwords in a macro"));
        QuickLook::snapBoth(rig.c->w(), "session-23-macro-recorded");

        const std::size_t before = rig.screen.injected().size();

        REQUIRE(rig.c->click("play"));
        UPDRAFT_TRY(rig.desk()->note().contains("It finished"), 10000);
        REQUIRE((rig.screen.injected().size() > before && rig.desk()->live())); // the session goes on

        const int steps = form->steps()->count();

        UPDRAFT_COMPARE(rig.c->text("record"), QString("Record…")); // it would replace that one now
        REQUIRE(rig.c->click("record"));
        UPDRAFT_COMPARE(rig.desk()->sure()->title(), QString("Replace the macro?"));
        rig.c->answer(false);
        REQUIRE((!rig.desk()->recording() && form->steps()->count() == steps));
    }

    // The server chooses the names it shows, so it could swap two of them: the right key under another name is
    // compared, on a console's first session too.
    void aMachineUnderAnotherNameIsComparedAgain()
    {
        Rig rig(kAll);

        rig.vouchAs("Lobby screen");
        REQUIRE((rig.c->vouched("Lobby screen") && !rig.c->vouched("Studio Mac")));
        rig.live(true);
        REQUIRE((rig.c->shown("verify") && !rig.desk()->verified()));
        REQUIRE_MESSAGE(rig.c->text("verifyText").startsWith("This machine was vouched for as “Lobby screen”"),
                        qPrintable(rig.c->text("verifyText")));
        QuickLook::snapBoth(rig.c->w(), "session-26-desktop-name");
        rig.clickScreen();
        rig.key(Qt::Key_A);
        test::Wait::wait(200);
        REQUIRE(rig.screen.injected().empty());
        REQUIRE(rig.c->click("match"));
        UPDRAFT_TRY(rig.c->vouched("Studio Mac"), 5000); // and nobody else has to compare it
    }

    void aMachineVouchedForBeforeItHadANameIsComparedOnce()
    {
        Rig rig(kAll);

        rig.vouchAs({});
        rig.live(true);
        REQUIRE((rig.c->shown("verify") && !rig.desk()->verified()));
        REQUIRE_MESSAGE(rig.c->text("verifyText").startsWith("Nobody has vouched for the name of this machine."),
                        qPrintable(rig.c->text("verifyText")));
        rig.clickScreen();
        rig.key(Qt::Key_A);
        test::Wait::wait(200);
        REQUIRE(rig.screen.injected().empty());
        REQUIRE(rig.c->click("match"));
        UPDRAFT_TRY(rig.c->vouched("Studio Mac"), 5000);
        REQUIRE(rig.c->click("end"));
        rig.c->answer(true);
        UPDRAFT_TRY(rig.tray->banner() == nullptr && !rig.desk()->live(), 5000);
        rig.live(true);
        REQUIRE((!rig.c->shown("verify") && rig.desk()->verified()));
    }

    // The first time, nobody has checked who answers: the picture may show, but nothing goes there and nothing is kept.
    void aMachineNobodyVouchedForIsComparedBeforeAnythingIsSent()
    {
        Rig rig(kAll, true, true, false);

        rig.ask();
        rig.consent(true);
        UPDRAFT_TRY(rig.c->shown("verify"), 10000); // when the codes differ
        REQUIRE(rig.c->click("differ"));
        UPDRAFT_COMPARE(rig.c->problem(), DeskReasons::text("codes-differ"));
        UPDRAFT_TRY(rig.tray->banner() == nullptr && !rig.desk()->live(), 5000);
        REQUIRE(!rig.c->vouched());

        rig.live(true);
        REQUIRE((rig.c->shown("verify") && !rig.desk()->verified()));

        const QString text = rig.c->text("verifyText");
        const QString code = rig.tray->banner()->code().mid(5);

        REQUIRE_MESSAGE((text.startsWith("Nobody has vouched for this machine.") && text.contains(code) &&
                         text.contains(QString::fromStdString(KeyFingerprint::of(rig.key())))),
                        qPrintable(text));
        REQUIRE(rig.c->click("macrosTool"));
        REQUIRE((!rig.desk()->capturing() && !QuickLook::enabled(rig.c->w(), "record") &&
                 rig.c->text("recordWhy") == "Compare the codes first."));
        UPDRAFT_COMPARE(QuickLook::unnamed(rig.c->w()), QString());
        QuickLook::snapBoth(rig.c->w(), "session-24-desktop-first");
        rig.clickScreen();
        rig.key(Qt::Key_A);
        test::Wait::wait(300);
        REQUIRE((rig.screen.injected().empty() && !rig.c->vouched()));
        REQUIRE(rig.c->click("match"));
        REQUIRE((!rig.c->shown("verify") && rig.desk()->verified()));
        UPDRAFT_TRY(rig.c->vouched(), 5000); // and nobody else has to compare it
        rig.take();
        rig.key(Qt::Key_A);
        UPDRAFT_TRY(!rig.screen.injected().empty(), 5000);
    }

    // A kill by signal runs the ordinary way out, on which held keys are let go.
    void aSignalLetsGo()
    {
#ifdef Q_OS_WIN
        UPDRAFT_SKIP("no signals here");
#else
        Rig r(kAll);

        r.live(true);
        QTest::keyPress(r.c->w(), Qt::Key_Shift);
        UPDRAFT_TRY(!r.screen.holdsNothing(), 3000);

        ui::QuitSignals quit;

        const auto onQuitRequested = [&]
        {
            r.tray.reset();
        };

        QObject::connect(&quit, &ui::QuitSignals::quitRequested,
                         onQuitRequested); // as leaving main() does
        ::raise(SIGTERM);
        UPDRAFT_TRY(r.tray == nullptr, 5000);
        REQUIRE((r.screen.holdsNothing() && !r.screen.capturing() && !r.screen.isOpen()));
#endif
    }

    // Closing the window ends the session, and lets go of what was held.
    void closingAsksAndLetsGo()
    {
        Rig rig(kAll);

        rig.live(true);
        QTest::keyPress(rig.c->w(), Qt::Key_Shift);
        UPDRAFT_TRY(!rig.screen.holdsNothing(), 3000);
        REQUIRE(!rig.c->w()->close());
        UPDRAFT_TRY(rig.screen.holdsNothing(), 3000); // the question has the keyboard now
        rig.c->answer(true);
        UPDRAFT_TRY(rig.c->w() == nullptr, 3000);
        UPDRAFT_TRY(rig.tray->banner() == nullptr, 5000);
    }

    void theQuestionGoesWithTheSession()
    {
        Rig rig(kAll);

        rig.live(true);
        REQUIRE(rig.c->click("end"));
        UPDRAFT_TRY(rig.c->shown("yes"), 3000);
        REQUIRE(QuickLook::click(rig.tray->banner()->window(), "end")); // the person there was faster
        UPDRAFT_TRY(!rig.desk()->live(), 5000);
        UPDRAFT_TRY(!rig.c->shown("yes"), 3000);
    }

    void withoutARelayItSaysSo()
    {
        Rig rig(kAll, false);

        rig.ask();
        UPDRAFT_TRY(rig.c->problem().contains("--desk"), 10000);
    }

    // The picture in a window of its own: keys, the way back, the mouse, and its actual size.
    void keysAndTheWayBack()
    {
        fleet_ui::DeskPane pane;

        pane.setControl(true);
        pane.setPicture(TestDesktop::pattern(400, 300, 0, 0));

        const auto stage =
            QuickLook::stage("Updraft.Fleet", "DeskPad", { 400, 300 }, { { "pane", QVariant::fromValue(&pane) } });
        QQuickItem* item = QuickLook::item(stage.get(), "desk");

        REQUIRE(item);
        item->forceActiveFocus();

        std::vector<desk::InputEvent> sent;

        const auto onInput = [&](const desk::InputEvent& e)
        {
            sent.push_back(e);
        };

        QObject::connect(&pane, &fleet_ui::DeskPane::input, onInput);
        QTest::keyClick(stage.get(), Qt::Key_Tab); // stays here, and goes there
        REQUIRE(item->hasActiveFocus());
        UPDRAFT_COMPARE(int(sent.at(0).usage), 0x2B);
        sent.clear();
        QTest::keyPress(stage.get(), Qt::Key_Shift, Qt::ShiftModifier);

#ifdef Q_OS_MACOS
        const auto ctrl = Qt::MetaModifier;
#else
        const auto ctrl = Qt::ControlModifier;
#endif

        QTest::keyPress(stage.get(), Qt::Key_Escape, ctrl | Qt::AltModifier | Qt::ShiftModifier);
        REQUIRE(!item->hasActiveFocus());

        desk::HeldInput held; // everything let go with the focus, and Esc not sent

        for (const auto& e : sent)
        {
            held.note(e);
            REQUIRE(e.usage != 0x29);
        }

        REQUIRE((sent.size() >= 2 && held.empty()));

        sent.clear();
        QTest::mouseDClick(stage.get(), Qt::LeftButton, {}, { 200, 150 }); // two presses and two releases, not three

        const auto count = [&](bool down)
        {
            const auto matches = [&](const auto& e)
            {
                return e.kind == desk::InputEvent::Kind::Button && e.down == down;
            };

            return std::ranges::count_if(sent, matches);
        };

        REQUIRE(item->hasActiveFocus());
        UPDRAFT_COMPARE(int(count(true)), 2);
        UPDRAFT_COMPARE(int(count(false)), 2);

        // One pointer: the other machine's, for as long as pictures answer.
        const auto blank = [&]
        {
            return item->cursor().shape() == Qt::BlankCursor;
        };

        QTest::mouseMove(stage.get(), { 100, 80 });
        UPDRAFT_TRY(blank(), 1000);
        pane.setPicture(TestDesktop::pattern(400, 300, 0, 9));
        pane.setControl(false); // only watching: this one points
        REQUIRE(!blank());
        pane.setControl(true);
        REQUIRE(blank());
        QTest::mouseMove(stage.get(), { 101, 80 });
        UPDRAFT_TRY(!blank(), 3000); // nothing came back
        pane.setPicture(TestDesktop::pattern(400, 300, 0, 0));
        REQUIRE(blank());
        pane.setText("Gone");
        REQUIRE(!blank());
        pane.setPicture(TestDesktop::pattern(400, 300, 0, 0));

        // A lighter session: their pointer comes by itself, and this computer's takes its looks.
        const auto arrow = std::make_shared<desk::Picture>(16, 16);

        std::fill_n(arrow->data(), 16 * arrow->stride(), std::uint8_t(0xFF));
        pane.setPointerApart(true);
        pane.setPointerLook(std::make_shared<desk::Pointer::Look>(desk::Pointer::Look
        {
            arrow,
            4,
            6
        }));
        QTest::mouseMove(stage.get(), { 110, 85 });
        UPDRAFT_TRY(item->cursor().shape() == Qt::BitmapCursor, 1000);
        test::Wait::wait(1000); // no picture has to answer a movement
        UPDRAFT_COMPARE(int(item->cursor().shape()), int(Qt::BitmapCursor));
        pane.setPointerAt(true, 110 / 400.0 + 0.0005, 85 / 300.0); // where this hand put it, but for rounding
        UPDRAFT_COMPARE(int(item->cursor().shape()), int(Qt::BitmapCursor));
        pane.setPointerAt(true, 0.75, 0.75); // the person there moved it: it is drawn where it is
        REQUIRE(blank());
        QTest::mouseMove(stage.get(), { 112, 85 }); // and follows this hand again
        UPDRAFT_TRY(item->cursor().shape() == Qt::BitmapCursor, 1000);
        pane.setPointerAt(false, 0.75, 0.75); // hidden there, as while typing
        REQUIRE(item->cursor().shape() != Qt::BitmapCursor);
        pane.setPointerApart(false);

        // A mouse that rests here is not sent again with every picture: the person there needs theirs, to press End.
        QTest::mouseMove(stage.get(), { 120, 90 });
        QuickLook::settle();
        sent.clear();

        for (int i = 1; i < 5; ++i)
        {
            pane.setPicture(TestDesktop::pattern(400, 300, 0, i));
            QuickLook::settle();
            pane.move(QPointF(120, 90));
        }

        REQUIRE(sent.empty());
        pane.move(QPointF(121, 90));
        REQUIRE((sent.size() == 1 && sent[0].kind == desk::InputEvent::Kind::Move));

        pane.setPicture(TestDesktop::pattern(1600, 1200, 0, 0));
        UPDRAFT_COMPARE(item->width(), 400.0);
        pane.setFit(false);
        UPDRAFT_COMPARE(item->width(), 1600 / stage->effectiveDevicePixelRatio());
    }

    void aCheckedNameIsShownAsOne()
    {
        const ui::DeskConsent consent({ QStringLiteral("Alex from IT"), true, true, 5, {}, 0, 0, true, false });

        REQUIRE(consent.points().join(QLatin1Char('\n')).startsWith("From Alex from IT, whose key was checked"));

        // Wayland: the desktop's own question has a switch of its own for control, which is off
        REQUIRE(ui::DeskConsent({ QStringLiteral("Alex"), true, true, 5, {}, 0, 0, true, true })
                    .points()
                    .join(QLatin1Char('\n'))
                    .contains("Allow Remote Interaction"));
        REQUIRE(!ui::DeskConsent({ QStringLiteral("Alex"), true, false, 5, {}, 0, 0, true, true })
                     .points()
                     .join(QLatin1Char('\n'))
                     .contains("Allow Remote Interaction"));

        using ui::WindowPlatform; // the banner stays in front only as an X11 window

        UPDRAFT_COMPARE(WindowPlatform::of("wayland-0", ":0", ""), QByteArray("xcb;wayland"));
        UPDRAFT_COMPARE(WindowPlatform::of("wayland-0", "", ""), QByteArray());
        UPDRAFT_COMPARE(WindowPlatform::of("wayland-0", ":0", "wayland"), QByteArray());
        UPDRAFT_COMPARE(WindowPlatform::of("", ":0", ""), QByteArray());

        const ui::DeskConsent own({ QStringLiteral("Alex from IT"), false, true, 5, {}, 0, 0, true, false });

        REQUIRE(own.points().join(QLatin1Char('\n')).startsWith("From “Alex from IT”, which was not checked"));
    }

    void noAnswerIsNo()
    {
        ui::DeskConsent consent({ QStringLiteral("A <b>name</b>"), true, true, 5, {}, 0, 0, true, false }, 1);

        consent.show();
        REQUIRE(QuickLook::text(consent.window(), "point").contains("<b>name</b>")); // as text
        UPDRAFT_TRY(!consent.isVisible(), 5000);
        REQUIRE(consent.unanswered());
        REQUIRE(!consent.allowed());

        ui::DeskConsent esc({ QStringLiteral("A"), true, false, 5, {}, 0, 0, true, false });

        esc.show();
        test::Wait::wait(100);
        QuickLook::item(esc.window(), "allow")->forceActiveFocus();
        QTest::keyClick(esc.window(), Qt::Key_Return); // Return means no, wherever the keyboard is
        REQUIRE(!esc.isVisible());
        REQUIRE(!esc.allowed());
        REQUIRE(!esc.unanswered());
    }

    void anAgentOfTheUsersOwnAlwaysAsks()
    {
        Rig rig(R"({"enabled":true,"ask":false})", true, false);

        rig.ask();
        UPDRAFT_TRY(rig.tray->consent() != nullptr, 10000);
        REQUIRE(rig.tray->consent()->points().first().contains("not checked"));

        {
            // all of it can be read, whatever its length
            test::Wait::wait(50);

            QQuickWindow* window = rig.tray->consent()->window();
            const QQuickItem* item = QuickLook::item(window, "points");
            const QQuickItem* deny = QuickLook::item(window, "deny");

            REQUIRE((item && deny && item->height() >= item->implicitHeight()));
            REQUIRE(item->mapToScene({ 0, item->height() }).y() < deny->mapToScene({}).y());
            REQUIRE(deny->mapToScene({ 0, deny->height() }).y() < window->height());
        }

        QuickLook::snapBoth(rig.tray->consent()->window(), "desk-5-consent-own-account");
        REQUIRE(!rig.screen.capturing());
        rig.consent(false);
        UPDRAFT_TRY(rig.c->problem() == DeskReasons::text("denied"), 15000);
    }

    void aFakeAgentGetsNothingWithoutThePerson()
    {
        desk_relay::RelayServer::Options ro;
        ro.agentKey = "x";
        ro.viewerKey = "y";
        desk_relay::RelayServer relay(ro);
        std::string why;

        REQUIRE_MESSAGE(relay.start(&why), why);

        const std::string url = "ws://127.0.0.1:" + std::to_string(relay.port());
        for (const bool withCommand : { false, true })
        {
            test::TempDir dir;
            const std::string session = fleet::DesktopGrant::newSession();

            relay.allow(session, base::Time::now() + std::chrono::minutes(5));

            const auto keys = desk::Handshake::KeyPair::make();
            const auto machineKey = base::Crypto::generateKeyPair();
            const test::Operator liar =
                test::Operator::everything("Alex from IT"); // a fleet it made up, with the real admin's name in it

            fleet::DesktopGrant grant
            {
                {
                    session,
                    480,
                    keys.publicKey,
                    url
                },
                fleet::DesktopGrant::Scope::Control
            };

            const auto built =
                fleet::CommandBuilder::buildDesktop(grant, std::string(32, 'a'), base::Time::now(), 0, 15);

            REQUIRE_MESSAGE(built.command, built.error);

            const std::string id = withCommand ? built.command->id : "evil";
            io::QtReactor reactor;
            int answers = 0;

            const auto handler = [&](const std::string& m, const base::Json& p)
            {
                base::Json object = base::Json::Object{};

                if (m == "deskAnswer")
                {
                    ++answers;
                }

                if (m == "deskHello")
                {
                    base::Json
                        // the proof's loose fields, and in the second round a command signed with a key of its own
                        json;
                    json.set("id", id)
                        .set("operator", "Nobody")
                        .set("minutes", 480)
                        .set("ask", false)
                        .set("fps", 60)
                        .set("macros", true)
                        .set("stage", "offered")
                        .set("kind", "session")
                        .set("scope", "control")
                        .set("session", session)
                        .set("viewer_key", base::Crypto::toBase64(keys.publicKey))
                        .set("relay", url)
                        .set("machine", std::string(32, 'a'))
                        .set("config", "/etc/updraft/agent.json");

                    if (withCommand)
                    {
                        json.set("command", test::Operators::sign(*built.command, liar))
                            .set("trust", *base::Json::parse(test::Operators::fleet({ &liar }).json()));
                    }

                    object.set("offer", json);
                }

                if (m == "deskSign")
                {
                    const auto hk = base::Crypto::fromBase64(p["key"].asString(), 32);

                    object.set("machine_key", base::Crypto::toBase64(machineKey.publicKey))
                        .set("ticket", fleet::RelayTicket::agent("x", session))
                        .set("signature", base::Crypto::toBase64(
                                              Signature::make(DocumentKind::Session,
                                                              fleet::SessionProof::text(session, keys.publicKey, *hk,
                                                                                        std::string(32, 'a')),
                                                              machineKey.secretKey)
                                                  ->signature));
                }

                return ipc::Reply::ok(object);
            };

            ipc::Server evil(reactor, handler);

            REQUIRE_MESSAGE(evil.listen(dir.filePath("a-desk"), false, &why), why);

            TestDesktop* testDesktop = nullptr;
            ui::DeskController::Options options;
            options.helloMs = 100;

            options.desktop = [&]
            {
                auto desktop = std::make_unique<TestDesktop>(TestDesktop::Options
                {
                    320,
                    200,
                    1,
                    30,
                    true
                });

                testDesktop = desktop.get();
                return desktop;
            };

            DeskQuickSink sink;
            QSettings prefs(QString::fromStdString(dir.filePath("p.ini")), QSettings::IniFormat);
            notify::Notifier notifier(&sink, &prefs);

            for (const auto& c : ui::TrayController::notificationCategories())
            {
                notifier.addCategory(c);
            }

            ui::DeskController tray({ QString::fromStdString(dir.filePath("a")) }, &notifier, options);

            tray.start();

            if (withCommand)
            {
                UPDRAFT_TRY(tray.consent() != nullptr, 5000); // it can only ask, like any program with a window
            }
            else
            {
                UPDRAFT_TRY(answers > 0 && sink.bodies.filter("was refused").size() == 1, 5000);
            }

            test::Wait::wait(700);
            REQUIRE(tray.banner() == nullptr);
            REQUIRE((testDesktop && !testDesktop->isOpen() && !testDesktop->capturing() &&
                     testDesktop->injected().empty()));

            if (withCommand)
            {
                const QString said = tray.consent()->points().join(QLatin1Char('\n'));

                REQUIRE_MESSAGE((said.contains("not checked") && said.contains("only if you expect it")),
                                qPrintable(said));
                REQUIRE(!said.contains("whose key was checked"));
            }
            else
            {
                REQUIRE(tray.consent() == nullptr);
            }
        }
    }

    void aStrangersSocketIsLeftAlone()
    {
        test::TempDir dir;
        io::QtReactor reactor;
        int calls = 0;
        std::string why;

        const auto handler = [&](const std::string&, const base::Json&)
        {
            ++calls;
            return ipc::Reply::ok();
        };

        ipc::Server evil(reactor, handler);

        REQUIRE(evil.listen(dir.filePath("a-desk"), false, &why));

        ui::DeskController::Options options;
        options.helloMs = 50;

        options.desktop = []
        {
            return std::make_unique<TestDesktop>();
        };

        options.serverLookup = [](std::intptr_t)
        {
            ipc::Peer peer;
            peer.known = true;
            peer.uid = 4242;

            return peer;
        };

        ui::DeskController tray({ QString::fromStdString(dir.filePath("a")) }, nullptr, options);

        tray.start();
        test::Wait::wait(500);
        UPDRAFT_COMPARE(calls, 0);
    }

    void aBannerOnEveryScreen()
    {
        ui::DeskBanners banners;
        const auto screens = QGuiApplication::screens();

        UPDRAFT_COMPARE(banners.all().size(), screens.size());

        if (const int want = qEnvironmentVariableIntValue("UPDRAFT_TEST_SCREENS"))
        {
            UPDRAFT_COMPARE(int(screens.size()), want);
        }

        banners.say("Shown");
        banners.setCode("123456");
        banners.present();

        for (qsizetype i = 0; i < screens.size(); ++i)
        {
            const ui::DeskBanner* one = banners.all().at(i);

            REQUIRE(one->isVisible());
            REQUIRE(screens[i]->geometry().contains(one->window()->geometry().center()));
            UPDRAFT_COMPARE(one->code(), QString("Code 123 456"));
        }

        int ends = 0;

        const auto onEndRequested = [&]
        {
            ++ends;
        };

        QObject::connect(&banners, &ui::DeskBanners::endRequested, onEndRequested);
        REQUIRE(QuickLook::click(banners.all().last()->window(), "end")); // any of them ends it
        UPDRAFT_COMPARE(ends, 1);
        banners.hide();
        test::Wait::wait(1200);

        for (const ui::DeskBanner* one : banners.all())
        {
            REQUIRE(!one->isVisible()); // and stays away once it is over
        }
    }
};

UPDRAFT_CASE(TstDeskQuick, aDesktopThatIsPreparedLater)
UPDRAFT_CASE(TstDeskQuick, theKeysOnlyAServiceMayPress)
UPDRAFT_CASE(TstDeskQuick, aControlSessionFromAskingToEnd)
UPDRAFT_CASE(TstDeskQuick, viewOnlyDeniedAndOwnersRefusal)
UPDRAFT_CASE(TstDeskQuick, soundFromTheToolbar)
UPDRAFT_CASE(TstDeskQuick, controlIsTakenAndGivenBack)
UPDRAFT_CASE(TstDeskQuick, thePersonThereAllowsOnlySeeing)
UPDRAFT_CASE(TstDeskQuick, aMachineWithAnotherKeyIsNotAsked)
UPDRAFT_CASE(TstDeskQuick, withoutAskingIsWrittenDown)
UPDRAFT_CASE(TstDeskQuick, aSentMacroAsksPausesAndEnds)
UPDRAFT_CASE(TstDeskQuick, aMacroIsMadeByHand)
UPDRAFT_CASE(TstDeskQuick, recordingFillsTheListAndPlays)
UPDRAFT_CASE(TstDeskQuick, aMachineUnderAnotherNameIsComparedAgain)
UPDRAFT_CASE(TstDeskQuick, aMachineVouchedForBeforeItHadANameIsComparedOnce)
UPDRAFT_CASE(TstDeskQuick, aMachineNobodyVouchedForIsComparedBeforeAnythingIsSent)
UPDRAFT_CASE(TstDeskQuick, aSignalLetsGo)
UPDRAFT_CASE(TstDeskQuick, closingAsksAndLetsGo)
UPDRAFT_CASE(TstDeskQuick, theQuestionGoesWithTheSession)
UPDRAFT_CASE(TstDeskQuick, withoutARelayItSaysSo)
UPDRAFT_CASE(TstDeskQuick, keysAndTheWayBack)
UPDRAFT_CASE(TstDeskQuick, aCheckedNameIsShownAsOne)
UPDRAFT_CASE(TstDeskQuick, noAnswerIsNo)
UPDRAFT_CASE(TstDeskQuick, anAgentOfTheUsersOwnAlwaysAsks)
UPDRAFT_CASE(TstDeskQuick, aFakeAgentGetsNothingWithoutThePerson)
UPDRAFT_CASE(TstDeskQuick, aStrangersSocketIsLeftAlone)
UPDRAFT_CASE(TstDeskQuick, aBannerOnEveryScreen)
UPDRAFT_CASE(TstDeskQuick, theirMouseAndKeyboardWait)
