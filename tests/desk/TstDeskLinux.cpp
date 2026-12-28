// The parts of the Linux backends that need no Linux desktop: telling Wayland from X11, logind's answers, what a
// portal offers and grants, coordinates and token storage; and, where libdbus and dbus-daemon are found, a whole
// conversation with a made-up portal on a private bus. No real desktop, portal or session bus is used.
#include "../../libs/desk/src/linux/LinuxSession.h"
#include "../../libs/desk/src/linux/PortalFacts.h"
#include "../../libs/desk/src/linux/PortalGrant.h"
#include "../../libs/desk/src/linux/PortalStream.h"
#include "../../libs/desk/src/linux/SeatState.h"
#include "../../libs/desk/src/linux/SessionType.h"
#include "../../libs/desk/src/linux/TokenStore.h"
#include "../../libs/desk/src/linux/UinputDevice.h"
#include "DeskLinuxRig.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/base/Text.h"
#include "updraft/desk/Pixels.h"
#include "updraft/desk/PointerShape.h"
#ifdef UPDRAFT_TEST_DBUS
#include "../../libs/desk/src/linux/Portal.h"
#endif
#ifdef __linux__
#include "../../libs/desk/src/linux/EvdevHold.h"
#include "hold/Ear.h"
#include "hold/Hand.h"
#endif

#ifdef UPDRAFT_TEST_DBUS
#include <algorithm>
#include <unistd.h>
#endif
#include <cstring>
#include <filesystem>
#include <map>

using namespace updraft;
using namespace updraft::desk;
using base::Json;

class TstDeskLinux
{
public:
    void whoIsAtTheScreen()
    {
        UPDRAFT_COMPARE(SeatState::session("# comment\nIS_ACTIVE=1\nACTIVE=c1\nACTIVE_UID=120\n"), std::string("c1"));
        UPDRAFT_COMPARE(SeatState::session(""), std::string());
        REQUIRE(SeatState::judge("Class=greeter\nLockedHint=no\n") == SessionState::NoUser);
        REQUIRE(SeatState::judge("Class=user\nLockedHint=no\n") == SessionState::Active);
        REQUIRE(SeatState::judge("Class=user\nLockedHint=yes\n") == SessionState::Locked);
        REQUIRE(SeatState::judge("") == SessionState::NoUser);
    }

    void inputForTheKernel()
    {
        const auto said = [](const InputEvent& e)
        {
            std::string out;

            for (const auto& v : UinputDevice::events(e))
            {
                out += std::to_string(v.type) + ":" + std::to_string(v.code) + "=" + std::to_string(v.value) + " ";
            }

            return out;
        };

        UPDRAFT_COMPARE(said(InputEvent::move(0, 0, 1)), std::string("3:0=0 3:1=65535 0:0=0 "));
        UPDRAFT_COMPARE(said(InputEvent::press(MouseButton::Right, true)), std::string("1:273=1 0:0=0 "));
        UPDRAFT_COMPARE(said(InputEvent::key(0x04, false)), std::string("1:30=0 0:0=0 ")); // A
        REQUIRE(said(InputEvent::scroll(0, 3)).starts_with("2:11=-"));                     // down is negative here
        UPDRAFT_COMPARE(said(InputEvent::type("a")), std::string());

        const std::vector<std::pair<int, int>> two
        {
            {
                1000,
                1000
            },
            {
                3000,
                500
            }
        };

        InputEvent event = InputEvent::move(1, 0.5, 1);

        UPDRAFT_COMPARE(UinputDevice::place(two, event), std::make_pair(0.625, 0.5));
        event.display = 0;
        UPDRAFT_COMPARE(UinputDevice::place({ { 800, 600 } }, event), std::make_pair(0.5, 1.0));
    }

    // The kernel's own devices, taken while somebody controls the machine. Only made-up ones, in a folder of their own.
    void theirDevicesAreHeld()
    {
#ifndef __linux__
        UPDRAFT_SKIP("not Linux");
#else
        using K = EvdevHold::Kind;

        REQUIRE((EvdevHold::kindOf("Updraft remote control", true, true, false) == K::Neither &&
                 EvdevHold::kindOf("USB Keyboard", true, false, false) == K::Keyboard));
        REQUIRE((EvdevHold::kindOf("Touchscreen", false, false, true) == K::Pointer &&
                 EvdevHold::kindOf("Power Button", false, false, false) == K::Neither));

        const test::TempDir dir;
        const holdtest::Hand mouse("Made-up mouse", false, dir.filePath(""));

        if (!mouse.ok())
        {
            UPDRAFT_SKIP("no uinput for this account");
        }

        std::atomic<int> out{ 0 };

        const auto onPressed = [&]
        {
            ++out;
        };

        EvdevHold hold(onPressed, dir.filePath(""));

        const auto becomes = [&](LocalInput s)
        {
            const auto done = [&]
            {
                return hold.hold(true) == s;
            };

            return test::Wait::until(done);
        };

        holdtest::Ear motion(mouse.node);

        REQUIRE(becomes(LocalInput::Cannot)); // no keyboard: nobody could press Escape
        mouse.move(1, 1);
        REQUIRE(motion.heard() > 0);

        const holdtest::Hand keys("Made-up keyboard", true, dir.filePath(""));
        holdtest::Ear typed(keys.node);

        keys.key(KEY_LEFTSHIFT, true);
        std::this_thread::sleep_for(std::chrono::milliseconds(900));
        REQUIRE(hold.hold(true) == LocalInput::Free); // not while a key is down
        keys.key(KEY_LEFTSHIFT, false);
        REQUIRE(becomes(LocalInput::Held));
        typed.heard();
        motion.heard();
        mouse.move(5, 5);
        keys.press(KEY_A);
        REQUIRE((motion.heard() == 0 && typed.heard() == 0));
        hold.hold(false);
        mouse.move(5, 5);
        REQUIRE(motion.heard() > 0);
        REQUIRE(becomes(LocalInput::Held));

        for (int i = 0; i < 3; ++i)
        {
            keys.press(KEY_ESC);
        }

        const auto isPressed = [&]
        {
            return out == 1;
        };

        REQUIRE(test::Wait::until(isPressed));
        typed.heard();
        keys.press(KEY_A);
        REQUIRE(typed.heard() > 0);
        hold.hold(false);
        REQUIRE(becomes(LocalInput::Held));
        std::this_thread::sleep_for(LocalHold::kLapse + std::chrono::milliseconds(300));
        motion.heard();
        mouse.move(5, 5);
        REQUIRE(motion.heard() > 0); // nobody renewed it
        hold.stop();
        UPDRAFT_COMPARE(int(out), 1);
#endif
    }

    void waylandIsNeverTakenForX11()
    {
        const auto kind = [](std::map<std::string, std::string> env)
        {
            auto path = [env](const char* n)
            {
                const auto found = env.find(n);

                return found == env.end() ? std::string() : found->second;
            };

            return SessionType::of(std::move(path));
        };

        REQUIRE(kind({ { "DISPLAY", ":0" } }) == SessionType::Kind::X11);
        REQUIRE(kind({ { "DISPLAY", ":0" }, { "WAYLAND_DISPLAY", "wayland-0" } }) == SessionType::Kind::Wayland);
        REQUIRE(kind({ { "DISPLAY", ":0" }, { "XDG_SESSION_TYPE", "wayland" } }) == SessionType::Kind::Wayland);
        REQUIRE(kind({ { "XDG_SESSION_TYPE", "tty" } }) == SessionType::Kind::None);
    }

    void logindAnswers()
    {
        REQUIRE(LinuxSession::parse("Active=yes\nLockedHint=no\n") == SessionState::Active);
        REQUIRE(LinuxSession::parse("LockedHint=yes\nActive=yes\n") == SessionState::Locked);
        REQUIRE(LinuxSession::parse("Active=no\nLockedHint=no\n") == SessionState::NoUser);
        REQUIRE(LinuxSession::parse("Active=yes\n") == SessionState::Unknown); // not told: not shared
        REQUIRE(LinuxSession::parse("") == SessionState::Unknown);
    }

    void onlyWhatThePortalOffers()
    {
        PortalFacts facts;

        REQUIRE(facts.permissions().view.find("does not offer screen sharing") != std::string::npos);
        facts.castVersion = 4;
        facts.sources = PortalFacts::Monitor;
        REQUIRE(facts.permissions().view.empty());
        REQUIRE(facts.permissions().control.find("screen sharing only") !=
                std::string::npos); // as on many wlroots desktops
        facts.remoteVersion = 1;
        facts.devices = PortalFacts::Pointer;
        REQUIRE(facts.permissions().control.find("keyboard and mouse") != std::string::npos);
        facts.devices |= PortalFacts::Keyboard;
        REQUIRE(facts.permissions().control.empty());
        REQUIRE((!facts.eis() && !facts.remoteTokens() && facts.castTokens() && !facts.permissions().localInput));
        facts.sources = 2; // windows only
        REQUIRE(!facts.permissions().view.empty());
        REQUIRE(!facts.permissions().control.empty());
    }

    void grantsAreReadWholeOrRefused()
    {
        std::string why;

        const auto read = [&](const char* text)
        {
            return PortalGrant::read(*Json::parse(text), &why);
        };

        const auto content = read(
            R"({"streams":[[42,{"position":[1920,0],"size":[1280,800],"mapping_id":"m"}],[43,{}]],"devices":3,"restore_token":"t"})");

        REQUIRE_MESSAGE(content, why);
        UPDRAFT_COMPARE(content->streams.size(), std::size_t(2));
        UPDRAFT_COMPARE(content->streams[0].node, 42u);
        UPDRAFT_COMPARE(content->streams[0].width, 1280.0);
        UPDRAFT_COMPARE(content->restoreToken, std::string("t"));

        for (const char* bad :
        {
            R"({})", R"({"streams":[]})", R"({"streams":[["x",{}]]})", R"({"streams":[[1]]})",
            R"({"streams":[[1,{"size":[1]}]]})", R"({"streams":[[1,{"size":[-1,5]}]]})", R"({"streams":[[-1,{}]]})",
            R"([])"
        })
        {
            why.clear();
            REQUIRE_MESSAGE(!read(bad), bad);
            REQUIRE(!why.empty());
        }
    }

    void positionsStayOnTheScreen()
    {
        PortalStream stream;
        stream.width = 1280;
        stream.height = 800;

        UPDRAFT_COMPARE(stream.at(0.5, 0.25, 0, 0).first, 640.0);
        UPDRAFT_COMPARE(stream.at(1, 1, 0, 0).first, 1279.0);
        UPDRAFT_COMPARE(stream.at(1, 1, 0, 0).second, 799.0);
        UPDRAFT_COMPARE(PortalStream().at(0.5, 0.5, 200, 100).second, 50.0); // no size from the portal: the picture's
        stream.pixelsWide = 1920;                                            // a screen scaled by 1.5
        stream.pixelsHigh = 1200;
        UPDRAFT_COMPARE(stream.forNotify("ubuntu:GNOME").at(0.5, 0.5, 0, 0).first, 960.0);
        UPDRAFT_COMPARE(stream.forNotify("KDE").at(0.5, 0.5, 0, 0).first, 640.0);
        UPDRAFT_COMPARE(stream.forNotify("").at(0.5, 0.5, 0, 0).first, 640.0);
    }

    void tokensArePrivateAndForgotten()
    {
        test::TempDir dir;
        const std::string file = dir.filePath("state/desk-portal.json");
        const TokenStore store(file);

        UPDRAFT_COMPARE(store.load(Scope::View), std::string());
        store.save(Scope::View, "a");
        store.save(Scope::Control, "b");
#ifndef _WIN32
        REQUIRE((std::filesystem::status(file).permissions() & std::filesystem::perms::mask) ==
                (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
#endif
        store.save(Scope::Control, "");
        UPDRAFT_COMPARE(store.load(Scope::View), std::string("a"));
        UPDRAFT_COMPARE(store.load(Scope::Control), std::string());
        REQUIRE(test::writeFile(file, "junk"));
        UPDRAFT_COMPARE(store.load(Scope::View), std::string());
    }

    // The video codecs' colours and the pointer drawn onto a picture, which Windows and X11 need.
    void sharedPixelWork()
    {
        Picture picture(16, 8);

        for (int i = 0; i < 16 * 8; ++i)
        {
            std::memcpy(picture.data() + i * 4, i % 16 < 8 ? "\x20\x40\xC0\xFF" : "\xF0\xF0\xF0\xFF", 4);
        }

        std::vector<std::uint8_t> nv12(20 * 8 * 3 / 2);

        Pixels::toNv12(picture, nv12.data(), nv12.data() + 20 * 8, 20);

        const auto back = Pixels::fromNv12(nv12.data(), nv12.data() + 20 * 8, 20, 16, 8);
        for (int i = 0; i < 16 * 8 * 4; ++i)
        {
            REQUIRE_MESSAGE(std::abs(int(back->pixels()[i]) - int(picture.pixels()[i])) <= 3, "byte " << i);
        }

        PointerShape shape;
        shape.width = shape.height = 2;
        shape.argb = { 0xFF0000FF, 0x00000000, 0x80800000, 0 };
        shape.invert = { 0, 0, 0, 1 };
        Picture black(4, 4);

        Pixels::drawPointer(&black, shape, 1, 1);
        UPDRAFT_COMPARE(int(black.pixels()[(1 * 4 + 1) * 4]), 255);     // blue, solid
        UPDRAFT_COMPARE(int(black.pixels()[(2 * 4 + 1) * 4 + 2]), 128); // half red over black
        UPDRAFT_COMPARE(int(black.pixels()[(2 * 4 + 2) * 4]), 255);     // inverted
        Pixels::drawPointer(&black, shape, -1, 3);                      // partly outside
        Pixels::drawPointer(&black, shape, 100, -100);
    }

    void controlIsOneRemoteDesktopSession()
    {
#ifndef UPDRAFT_TEST_DBUS
        UPDRAFT_SKIP("no libdbus or dbus-daemon here");
#else
        DeskLinuxRig r;
        const PortalFacts facts = r.portal->facts();

        UPDRAFT_COMPARE(facts.castVersion, 5u);
        UPDRAFT_COMPARE(facts.devices, 7u);

        PortalGrant grant;

        REQUIRE_MESSAGE(
            r.portal->start(Scope::Control, facts, "old-token", &grant, &r.err, 5000) == Portal::Outcome::Ok, r.err);
        UPDRAFT_COMPARE(grant.streams.size(), std::size_t(1));
        UPDRAFT_COMPARE(grant.streams[0].mapping, std::string("screen-2"));
        UPDRAFT_COMPARE(grant.restoreToken, std::string("next-token"));

        std::vector<std::string> order;

        for (const auto& c : r.fake.calls())
        {
            if (c.method != "Get")
            {
                order.push_back(c.method);
            }
        }

        UPDRAFT_COMPARE(base::Text::join(order, " "), std::string("CreateSession SelectDevices SelectSources Start"));

        const Json devices = r.fake.last("SelectDevices")->args[std::size_t(1)];
        const Json sources = r.fake.last("SelectSources")->args[std::size_t(1)];

        UPDRAFT_COMPARE(devices["types"].asInt(), std::int64_t(3));
        UPDRAFT_COMPARE(devices["restore_token"].asString(), std::string("old-token"));
        REQUIRE(!sources.contains("restore_token")); // the session's owner alone keeps it
        UPDRAFT_COMPARE(sources["types"].asInt(), std::int64_t(1));

        REQUIRE(r.portal->openPipeWire(&r.err));
        REQUIRE(r.portal->connectToEis(&r.err));
        REQUIRE(r.portal->move(42, 640, 400));
        REQUIRE(r.portal->button(0x110, true));
        REQUIRE(r.portal->key(30, true));
        REQUIRE(r.portal->scroll(0, 3)); // each was taken before the next went out
        UPDRAFT_COMPARE(r.fake.calls().back().method, std::string("NotifyPointerAxisDiscrete"));

        const Json move = r.fake.last("NotifyPointerMotionAbsolute")->args;

        UPDRAFT_COMPARE(move[std::size_t(2)].asInt(), std::int64_t(42));
        UPDRAFT_COMPARE(move[std::size_t(3)].asNumber(), 640.0);
        UPDRAFT_COMPARE(r.fake.last("NotifyKeyboardKeycode")->args[std::size_t(2)].asInt(), std::int64_t(30));

        std::atomic<bool> closed{ false };

        const auto onClosed = [&]
        {
            closed = true;
        };

        r.portal->onClosed(onClosed);
        r.fake.closeSession(); // the person ended it from their desktop

        const auto done = [&]
        {
            return closed.load();
        };

        REQUIRE(test::Wait::until(done));
        REQUIRE(!r.portal->key(30, false)); // nothing goes to a session that is over
#endif
    }

    void viewingUsesScreenCastAlone()
    {
#ifndef UPDRAFT_TEST_DBUS
        UPDRAFT_SKIP("no libdbus or dbus-daemon here");
#else
        DeskLinuxRig r;

        r.fake.properties =
        {
            {
                "ScreenCast.version",
                4
            },
            {
                "ScreenCast.AvailableSourceTypes",
                1
            },
            {
                "ScreenCast.AvailableCursorModes",
                1
            }
        };

        const PortalFacts facts = r.portal->facts();

        UPDRAFT_COMPARE(facts.remoteVersion, 0u);
        REQUIRE(!facts.permissions().control.empty());

        PortalGrant grant;

        REQUIRE_MESSAGE(r.portal->start(Scope::View, facts, "tok", &grant, &r.err, 5000) == Portal::Outcome::Ok, r.err);
        REQUIRE(!r.fake.last("SelectDevices"));

        const Json sources = r.fake.last("SelectSources")->args[std::size_t(1)];

        UPDRAFT_COMPARE(sources["restore_token"].asString(), std::string("tok"));
        REQUIRE(!sources.contains("cursor_mode")); // not offered, so not asked for
        r.portal->close();
        REQUIRE(r.fake.last("Close"));
#endif
    }

    void refusalsEndCleanly()
    {
#ifndef UPDRAFT_TEST_DBUS
        UPDRAFT_SKIP("no libdbus or dbus-daemon here");
#else
        DeskLinuxRig r;
        const PortalFacts facts = r.portal->facts();
        PortalGrant grant;
        r.fake.responses["Start"] = 1;

        REQUIRE(r.portal->start(Scope::Control, facts, {}, &grant, &r.err, 5000) == Portal::Outcome::Refused);
        r.fake.responses["Start"] = 0;
        r.fake.devices = 2; // the person allowed the mouse but not the keyboard
        REQUIRE(r.portal->start(Scope::Control, facts, {}, &grant, &r.err, 5000) == Portal::Outcome::NoControl);
        r.fake.devices = 3;
        r.fake.refuseTokens = true;
        REQUIRE(r.portal->start(Scope::Control, facts, "stale", &grant, &r.err, 5000) == Portal::Outcome::Failed);
        REQUIRE(r.portal->start(Scope::Control, facts, {}, &grant, &r.err, 5000) == Portal::Outcome::Ok);
        r.fake.responses["Start"] = 99; // the dialog stays up until we give up

        const auto work = [&]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            r.portal->interrupt();
        };

        std::thread stop(work);

        REQUIRE(r.portal->start(Scope::Control, facts, {}, &grant, &r.err, 20000) == Portal::Outcome::Failed);
        stop.join();

        const auto done = [&]
        {
            const auto last = r.fake.last("Close");

            return last && last->path.find("/session/") != std::string::npos;
        };

        REQUIRE(test::Wait::until(done));
#endif
    }

    // A portal or a bus that crashes says nothing of the session; seen on GNOME 48, where the input went on working.
    void aPortalThatDiesEndsTheSession()
    {
#ifndef UPDRAFT_TEST_DBUS
        UPDRAFT_SKIP("no libdbus or dbus-daemon here");
#else
        for (const bool bus : { false, true })
        {
            DeskLinuxRig rig;
            const PortalFacts facts = rig.portal->facts();
            PortalGrant grant;

            REQUIRE_MESSAGE(rig.portal->start(Scope::Control, facts, {}, &grant, &rig.err, 5000) == Portal::Outcome::Ok,
                            rig.err);

            std::atomic<int> closed{ 0 };

            const auto onClosed = [&]
            {
                ++closed;
            };

            rig.portal->onClosed(onClosed);

            if (bus)
            {
                rig.bus.stop();
            }
            else
            {
                rig.fake.crash();
            }

            const auto done = [&]
            {
                return closed == 1;
            };

            REQUIRE(test::Wait::until(done));
            REQUIRE(!rig.portal->key(30, true));
        }

        DeskLinuxRig rig; // and one that dies while its dialog is up
        const PortalFacts facts = rig.portal->facts();
        rig.fake.responses["Start"] = 99;
        PortalGrant grant;
        std::thread crash(
            [&]
            {
                const auto done = [&]
                {
                    return rig.fake.last("Start").has_value();
                };

                test::Wait::until(done);
                rig.fake.crash();
            });
        const auto began = Clock::now();

        REQUIRE(rig.portal->start(Scope::Control, facts, {}, &grant, &rig.err, 20000) == Portal::Outcome::Failed);
        crash.join();
        REQUIRE(Clock::now() - began < std::chrono::seconds(10));
        REQUIRE_MESSAGE(rig.err.find("stopped") != std::string::npos, rig.err);
#endif
    }
};

UPDRAFT_CASE(TstDeskLinux, whoIsAtTheScreen)
UPDRAFT_CASE(TstDeskLinux, inputForTheKernel)
UPDRAFT_CASE(TstDeskLinux, theirDevicesAreHeld)
UPDRAFT_CASE(TstDeskLinux, waylandIsNeverTakenForX11)
UPDRAFT_CASE(TstDeskLinux, logindAnswers)
UPDRAFT_CASE(TstDeskLinux, onlyWhatThePortalOffers)
UPDRAFT_CASE(TstDeskLinux, grantsAreReadWholeOrRefused)
UPDRAFT_CASE(TstDeskLinux, positionsStayOnTheScreen)
UPDRAFT_CASE(TstDeskLinux, tokensArePrivateAndForgotten)
UPDRAFT_CASE(TstDeskLinux, sharedPixelWork)
UPDRAFT_CASE(TstDeskLinux, controlIsOneRemoteDesktopSession)
UPDRAFT_CASE(TstDeskLinux, viewingUsesScreenCastAlone)
UPDRAFT_CASE(TstDeskLinux, refusalsEndCleanly)
UPDRAFT_CASE(TstDeskLinux, aPortalThatDiesEndsTheSession)
