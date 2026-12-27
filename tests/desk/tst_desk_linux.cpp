// The parts of the Linux backends that need no Linux desktop: telling Wayland from X11, logind's answers, what a
// portal offers and grants, coordinates and token storage; and, where libdbus and dbus-daemon are found, a whole
// conversation with a made-up portal on a private bus. No real desktop, portal or session bus is used.
#include "linux/LinuxSession.h"
#include "linux/PortalTypes.h"
#include "linux/SeatState.h"
#include "linux/SessionType.h"
#include "linux/UinputDevice.h"

#ifdef __linux__
#include "hold/Hand.h"
#include "linux/EvdevHold.h"
#endif

#ifdef UPDRAFT_TEST_DBUS
#include "ChildProcess.h"
#include "linux/Portal.h"

#include <algorithm>
#include <unistd.h>
#endif

#include "updraft/base/Text.h"
#include "updraft/desk/Pixels.h"

#include "Files.h"
#include "Test.h"
#include "TestUtil.h"

#include <cstring>
#include <filesystem>
#include <map>

using namespace updraft;
using namespace updraft::desk;
using base::Json;

#ifdef UPDRAFT_TEST_DBUS
namespace
{

// Answers like xdg-desktop-portal, as told, and writes down every call.
class FakePortal
{
public:
    std::map<std::string, std::uint32_t> properties
    {
        {
            "ScreenCast.version",
            5
        },
        {
            "ScreenCast.AvailableSourceTypes",
            3
        },
        {
            "ScreenCast.AvailableCursorModes",
            7
        },
        {
            "RemoteDesktop.version",
            2
        },
        {
            "RemoteDesktop.AvailableDeviceTypes",
            7
        }
    };
    std::map<std::string, std::uint32_t> responses; // by method; 0 unless set; 99 = never answers
    std::uint32_t devices = 3;
    bool refuseTokens = false;

    bool start(const std::string& address)
    {
        dbus_threads_init_default();
        DBusError e;
        dbus_error_init(&e);
        // the bus's socket is there a moment before it answers
        test::Wait::until(
            [&]
            {
                dbus_error_free(&e);
                m_c = dbus_connection_open_private(address.c_str(), &e);
                return m_c != nullptr;
            });

        if (!m_c || !dbus_bus_register(m_c, &e))
        {
            return false;
        }

        dbus_connection_set_exit_on_disconnect(m_c, false);

        if (dbus_bus_request_name(m_c, "org.freedesktop.portal.Desktop", 0, &e) !=
            DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
        {
            return false;
        }

        m_thread = std::thread(
            [this]
            {
                run();
            });
        return true;
    }

    ~FakePortal() { crash(); }

    void crash() // gone from the bus without a word
    {
        m_on = false;

        if (m_thread.joinable())
        {
            m_thread.join();
        }

        if (m_c)
        {
            dbus_connection_close(m_c);
            dbus_connection_unref(m_c);
        }

        m_c = nullptr;
    }

    struct Call
    {
        std::string method, path;
        Json args;
    };

    std::vector<Call> calls()
    {
        const std::lock_guard l(m_lock);
        return m_calls;
    }

    std::optional<Call> last(const std::string& method)
    {
        const auto all = calls();
        for (auto c = all.rbegin(); c != all.rend(); ++c)
        {
            if (c->method == method)
            {
                return *c;
            }
        }

        return std::nullopt;
    }

    void closeSession()
    {
        DBusMessage* m = dbus_message_new_signal(m_session.c_str(), "org.freedesktop.portal.Session", "Closed");
        dbus_connection_send(m_c, m, nullptr);
        dbus_message_unref(m);
        dbus_connection_flush(m_c);
    }

private:
    void run()
    {
        while (m_on && dbus_connection_read_write(m_c, 20))
        {
            while (DBusMessage* m = dbus_connection_pop_message(m_c))
            {
                if (dbus_message_get_type(m) == DBUS_MESSAGE_TYPE_METHOD_CALL)
                {
                    handle(m);
                }

                dbus_message_unref(m);
            }
        }
    }

    static void variantU(DBusMessageIter* it, std::uint32_t v)
    {
        DBusMessageIter x;
        dbus_message_iter_open_container(it, DBUS_TYPE_VARIANT, "u", &x);
        dbus_message_iter_append_basic(&x, DBUS_TYPE_UINT32, &v);
        dbus_message_iter_close_container(it, &x);
    }

    static void entry(DBusMessageIter* dict, const char* key, const char* type,
                      const std::function<void(DBusMessageIter*)>& fill)
    {
        DBusMessageIter e, v;
        dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, nullptr, &e);
        dbus_message_iter_append_basic(&e, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&e, DBUS_TYPE_VARIANT, type, &v);
        fill(&v);
        dbus_message_iter_close_container(&e, &v);
        dbus_message_iter_close_container(dict, &e);
    }

    static void text(DBusMessageIter* it, const std::string& s)
    {
        const char* p = s.c_str();
        dbus_message_iter_append_basic(it, DBUS_TYPE_STRING, &p);
    }

    static void pair(DBusMessageIter* it, std::int32_t a, std::int32_t b)
    {
        DBusMessageIter s;
        dbus_message_iter_open_container(it, DBUS_TYPE_STRUCT, nullptr, &s);
        dbus_message_iter_append_basic(&s, DBUS_TYPE_INT32, &a);
        dbus_message_iter_append_basic(&s, DBUS_TYPE_INT32, &b);
        dbus_message_iter_close_container(it, &s);
    }

    void handle(DBusMessage* m)
    {
        const std::string method = dbus_message_get_member(m), path = dbus_message_get_path(m);
        const Json args = BusMessage::read(m).args;

        {
            const std::lock_guard l(m_lock);
            m_calls.push_back({ method, path, args });
        }

        DBusMessage* answer = dbus_message_new_method_return(m);
        DBusMessageIter it;
        dbus_message_iter_init_append(answer, &it);

        if (method == "Get")
        {
            const std::string iface = args[std::size_t(0)].asString();
            const auto p = properties.find(iface.substr(iface.rfind('.') + 1) + "." + args[std::size_t(1)].asString());
            if (p == properties.end())
            {
                dbus_message_unref(answer);
                answer = dbus_message_new_error(m, "org.freedesktop.DBus.Error.InvalidArgs", "no such interface");
            }
            else
            {
                variantU(&it, p->second);
            }
        }
        else if (method == "OpenPipeWireRemote" || method == "ConnectToEIS")
        {
            int fds[2];
            REQUIRE(::pipe(fds) == 0);
            dbus_message_iter_append_basic(&it, DBUS_TYPE_UNIX_FD, &fds[0]);
            ::close(fds[0]);
            ::close(fds[1]);
        }
        else if (const std::string token = args[args.size() ? args.size() - 1 : 0]["handle_token"].asString();
                 !token.empty())
        {
            return request(m, answer, &it, method, args, token);
        }

        if (!dbus_message_get_no_reply(m))
        {
            dbus_connection_send(m_c, answer, nullptr);
        }

        dbus_message_unref(answer);
        dbus_connection_flush(m_c);
    }

    void request(DBusMessage* m, DBusMessage* answer, DBusMessageIter* it, const std::string& method, const Json& args,
                 const std::string& token)
    {
        std::string sender = std::string(dbus_message_get_sender(m)).substr(1);
        std::replace(sender.begin(), sender.end(), '.', '_');
        const std::string path = "/org/freedesktop/portal/desktop/request/" + sender + "/" + token;
        const char* p = path.c_str();
        dbus_message_iter_append_basic(it, DBUS_TYPE_OBJECT_PATH, &p);
        dbus_connection_send(m_c, answer, nullptr);
        dbus_message_unref(answer);
        const Json& options = args[args.size() - 1];
        std::uint32_t code = responses.contains(method) ? responses[method] : 0;

        if (refuseTokens && options.contains("restore_token"))
        {
            code = 2;
        }

        if (code != 99)
        {
            respond(path, method, code, options["session_handle_token"].asString());
        }

        dbus_connection_flush(m_c);
    }

    void respond(const std::string& path, const std::string& method, std::uint32_t code,
                 const std::string& sessionToken)
    {
        DBusMessage* s = dbus_message_new_signal(path.c_str(), "org.freedesktop.portal.Request", "Response");
        DBusMessageIter it, dict;
        dbus_message_iter_init_append(s, &it);
        dbus_message_iter_append_basic(&it, DBUS_TYPE_UINT32, &code);
        dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);

        if (method == "CreateSession")
        {
            m_session = "/org/freedesktop/portal/desktop/session/" + sessionToken;
            entry(&dict, "session_handle", "s",
                  [&](DBusMessageIter* v)
                  {
                      text(v, m_session);
                  });
        }

        if (method == "Start" && code == 0)
        {
            entry(&dict, "devices", "u",
                  [&](DBusMessageIter* v)
                  {
                      dbus_message_iter_append_basic(v, DBUS_TYPE_UINT32, &devices);
                  });
            entry(&dict, "restore_token", "s",
                  [&](DBusMessageIter* v)
                  {
                      text(v, "next-token");
                  });
            entry(&dict, "streams", "a(ua{sv})",
                  [&](DBusMessageIter* v)
                  {
                      DBusMessageIter list, one, props;
                      dbus_message_iter_open_container(v, DBUS_TYPE_ARRAY, "(ua{sv})", &list);
                      dbus_message_iter_open_container(&list, DBUS_TYPE_STRUCT, nullptr, &one);
                      const std::uint32_t node = 42;
                      dbus_message_iter_append_basic(&one, DBUS_TYPE_UINT32, &node);
                      dbus_message_iter_open_container(&one, DBUS_TYPE_ARRAY, "{sv}", &props);
                      entry(&props, "position", "(ii)",
                            [](DBusMessageIter* x)
                            {
                                pair(x, 1920, 0);
                            });
                      entry(&props, "size", "(ii)",
                            [](DBusMessageIter* x)
                            {
                                pair(x, 1280, 800);
                            });
                      entry(&props, "mapping_id", "s",
                            [](DBusMessageIter* x)
                            {
                                text(x, "screen-2");
                            });
                      dbus_message_iter_close_container(&one, &props);
                      dbus_message_iter_close_container(&list, &one);
                      dbus_message_iter_close_container(v, &list);
                  });
        }

        dbus_message_iter_close_container(&it, &dict);
        dbus_connection_send(m_c, s, nullptr);
        dbus_message_unref(s);
    }

    DBusConnection* m_c = nullptr;
    std::mutex m_lock;
    std::vector<Call> m_calls;
    std::string m_session;
    std::atomic<bool> m_on{ true };
    std::thread m_thread;
};

// A bus of the test's own, in its own folder.
class PrivateBus
{
public:
    std::string address;

    bool start()
    {
        const std::string conf = m_dir.filePath("bus.conf"), socket = m_dir.filePath("s");
        test::writeFile(
            conf,
            "<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-BUS Bus Configuration 1.0//EN\" "
            "\"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\"><busconfig><type>session</type><listen>unix:path=" +
                socket +
                "</listen><auth>EXTERNAL</auth><policy context=\"default\"><allow send_destination=\"*\" eavesdrop=\"true\"/>"
                "<allow eavesdrop=\"true\"/><allow own=\"*\"/></policy></busconfig>");
        m_daemon.start(DBUS_DAEMON, { "--config-file=" + conf, "--nofork", "--nopidfile" });
        address = "unix:path=" + socket;
        return m_daemon.waitForStarted() && test::Wait::until(
                                                [&]
                                                {
                                                    return std::filesystem::exists(socket);
                                                });
    }

    ~PrivateBus() { stop(); }

    void stop()
    {
        m_daemon.kill();
        m_daemon.waitForFinished(5000);
    }

private:
    test::TempDir m_dir;
    test::Process m_daemon;
};

struct Rig
{
    PrivateBus bus;
    FakePortal fake;
    std::unique_ptr<Portal> portal;
    std::string err;

    Rig()
    {
        REQUIRE(bus.start());
        REQUIRE(fake.start(bus.address));
        auto b = Bus::open(bus.address, &err);
        REQUIRE_MESSAGE(b, err);
        portal = std::make_unique<Portal>(std::move(b));
    }
};

} // namespace
#endif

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

        InputEvent e = InputEvent::move(1, 0.5, 1);
        UPDRAFT_COMPARE(UinputDevice::place(two, e), std::make_pair(0.625, 0.5));
        e.display = 0;
        UPDRAFT_COMPARE(UinputDevice::place({ { 800, 600 } }, e), std::make_pair(0.5, 1.0));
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
        EvdevHold h(
            [&]
            {
                ++out;
            },
            dir.filePath(""));
        const auto becomes = [&](LocalInput s)
        {
            return test::Wait::until(
                [&]
                {
                    return h.hold(true) == s;
                });
        };

        holdtest::Ear motion(mouse.node);
        REQUIRE(becomes(LocalInput::Cannot)); // no keyboard: nobody could press Escape
        mouse.move(1, 1);
        REQUIRE(motion.heard() > 0);
        const holdtest::Hand keys("Made-up keyboard", true, dir.filePath(""));
        holdtest::Ear typed(keys.node);
        keys.key(KEY_LEFTSHIFT, true);
        std::this_thread::sleep_for(std::chrono::milliseconds(900));
        REQUIRE(h.hold(true) == LocalInput::Free); // not while a key is down
        keys.key(KEY_LEFTSHIFT, false);
        REQUIRE(becomes(LocalInput::Held));
        typed.heard();
        motion.heard();
        mouse.move(5, 5);
        keys.press(KEY_A);
        REQUIRE((motion.heard() == 0 && typed.heard() == 0));
        h.hold(false);
        mouse.move(5, 5);
        REQUIRE(motion.heard() > 0);
        REQUIRE(becomes(LocalInput::Held));

        for (int i = 0; i < 3; ++i)
        {
            keys.press(KEY_ESC);
        }

        REQUIRE(test::Wait::until(
            [&]
            {
                return out == 1;
            }));
        typed.heard();
        keys.press(KEY_A);
        REQUIRE(typed.heard() > 0);
        h.hold(false);
        REQUIRE(becomes(LocalInput::Held));
        std::this_thread::sleep_for(LocalHold::kLapse + std::chrono::milliseconds(300));
        motion.heard();
        mouse.move(5, 5);
        REQUIRE(motion.heard() > 0); // nobody renewed it
        h.stop();
        UPDRAFT_COMPARE(int(out), 1);
#endif
    }

    void waylandIsNeverTakenForX11()
    {
        const auto kind = [](std::map<std::string, std::string> env)
        {
            return SessionType::of(
                [env](const char* n)
                {
                    const auto i = env.find(n);
                    return i == env.end() ? std::string() : i->second;
                });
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
        PortalFacts f;
        REQUIRE(f.permissions().view.find("does not offer screen sharing") != std::string::npos);
        f.castVersion = 4;
        f.sources = PortalFacts::Monitor;
        REQUIRE(f.permissions().view.empty());
        REQUIRE(f.permissions().control.find("screen sharing only") !=
                std::string::npos); // as on many wlroots desktops
        f.remoteVersion = 1;
        f.devices = PortalFacts::Pointer;
        REQUIRE(f.permissions().control.find("keyboard and mouse") != std::string::npos);
        f.devices |= PortalFacts::Keyboard;
        REQUIRE(f.permissions().control.empty());
        REQUIRE((!f.eis() && !f.remoteTokens() && f.castTokens() && !f.permissions().localInput));
        f.sources = 2; // windows only
        REQUIRE(!f.permissions().view.empty());
        REQUIRE(!f.permissions().control.empty());
    }

    void grantsAreReadWholeOrRefused()
    {
        std::string why;
        const auto read = [&](const char* text)
        {
            return PortalGrant::read(*Json::parse(text), &why);
        };

        const auto g = read(
            R"({"streams":[[42,{"position":[1920,0],"size":[1280,800],"mapping_id":"m"}],[43,{}]],"devices":3,"restore_token":"t"})");
        REQUIRE_MESSAGE(g, why);
        UPDRAFT_COMPARE(g->streams.size(), std::size_t(2));
        UPDRAFT_COMPARE(g->streams[0].node, 42u);
        UPDRAFT_COMPARE(g->streams[0].width, 1280.0);
        UPDRAFT_COMPARE(g->restoreToken, std::string("t"));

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
        PortalStream s;
        s.width = 1280;
        s.height = 800;
        UPDRAFT_COMPARE(s.at(0.5, 0.25, 0, 0).first, 640.0);
        UPDRAFT_COMPARE(s.at(1, 1, 0, 0).first, 1279.0);
        UPDRAFT_COMPARE(s.at(1, 1, 0, 0).second, 799.0);
        UPDRAFT_COMPARE(PortalStream().at(0.5, 0.5, 200, 100).second, 50.0); // no size from the portal: the picture's
        s.pixelsWide = 1920;                                                 // a screen scaled by 1.5
        s.pixelsHigh = 1200;
        UPDRAFT_COMPARE(s.forNotify("ubuntu:GNOME").at(0.5, 0.5, 0, 0).first, 960.0);
        UPDRAFT_COMPARE(s.forNotify("KDE").at(0.5, 0.5, 0, 0).first, 640.0);
        UPDRAFT_COMPARE(s.forNotify("").at(0.5, 0.5, 0, 0).first, 640.0);
    }

    void tokensArePrivateAndForgotten()
    {
        test::TempDir dir;
        const std::string file = dir.filePath("state/desk-portal.json");
        const TokenStore t(file);
        UPDRAFT_COMPARE(t.load(Scope::View), std::string());
        t.save(Scope::View, "a");
        t.save(Scope::Control, "b");
#ifndef _WIN32
        REQUIRE((std::filesystem::status(file).permissions() & std::filesystem::perms::mask) ==
                (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
#endif
        t.save(Scope::Control, "");
        UPDRAFT_COMPARE(t.load(Scope::View), std::string("a"));
        UPDRAFT_COMPARE(t.load(Scope::Control), std::string());
        REQUIRE(test::writeFile(file, "junk"));
        UPDRAFT_COMPARE(t.load(Scope::View), std::string());
    }

    // The video codecs' colours and the pointer drawn onto a picture, which Windows and X11 need.
    void sharedPixelWork()
    {
        Picture p(16, 8);

        for (int i = 0; i < 16 * 8; ++i)
        {
            std::memcpy(p.data() + i * 4, i % 16 < 8 ? "\x20\x40\xC0\xFF" : "\xF0\xF0\xF0\xFF", 4);
        }

        std::vector<std::uint8_t> nv12(20 * 8 * 3 / 2);
        Pixels::toNv12(p, nv12.data(), nv12.data() + 20 * 8, 20);

        const auto back = Pixels::fromNv12(nv12.data(), nv12.data() + 20 * 8, 20, 16, 8);
        for (int i = 0; i < 16 * 8 * 4; ++i)
        {
            REQUIRE_MESSAGE(std::abs(int(back->pixels()[i]) - int(p.pixels()[i])) <= 3, "byte " << i);
        }

        PointerShape c;
        c.width = c.height = 2;
        c.argb = { 0xFF0000FF, 0x00000000, 0x80800000, 0 };
        c.invert = { 0, 0, 0, 1 };
        Picture black(4, 4);
        Pixels::drawPointer(&black, c, 1, 1);
        UPDRAFT_COMPARE(int(black.pixels()[(1 * 4 + 1) * 4]), 255);     // blue, solid
        UPDRAFT_COMPARE(int(black.pixels()[(2 * 4 + 1) * 4 + 2]), 128); // half red over black
        UPDRAFT_COMPARE(int(black.pixels()[(2 * 4 + 2) * 4]), 255);     // inverted
        Pixels::drawPointer(&black, c, -1, 3);                          // partly outside
        Pixels::drawPointer(&black, c, 100, -100);
    }

    void controlIsOneRemoteDesktopSession()
    {
#ifndef UPDRAFT_TEST_DBUS
        UPDRAFT_SKIP("no libdbus or dbus-daemon here");
#else
        Rig r;
        const PortalFacts f = r.portal->facts();
        UPDRAFT_COMPARE(f.castVersion, 5u);
        UPDRAFT_COMPARE(f.devices, 7u);
        PortalGrant g;
        REQUIRE_MESSAGE(r.portal->start(Scope::Control, f, "old-token", &g, &r.err, 5000) == Portal::Outcome::Ok,
                        r.err);
        UPDRAFT_COMPARE(g.streams.size(), std::size_t(1));
        UPDRAFT_COMPARE(g.streams[0].mapping, std::string("screen-2"));
        UPDRAFT_COMPARE(g.restoreToken, std::string("next-token"));
        std::vector<std::string> order;

        for (const auto& c : r.fake.calls())
        {
            if (c.method != "Get")
            {
                order.push_back(c.method);
            }
        }

        UPDRAFT_COMPARE(base::Text::join(order, " "), std::string("CreateSession SelectDevices SelectSources Start"));
        const Json devices = r.fake.last("SelectDevices")->args[std::size_t(1)],
                   sources = r.fake.last("SelectSources")->args[std::size_t(1)];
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
        r.portal->onClosed(
            [&]
            {
                closed = true;
            });
        r.fake.closeSession(); // the person ended it from their desktop
        REQUIRE(test::Wait::until(
            [&]
            {
                return closed.load();
            }));
        REQUIRE(!r.portal->key(30, false)); // nothing goes to a session that is over
#endif
    }

    void viewingUsesScreenCastAlone()
    {
#ifndef UPDRAFT_TEST_DBUS
        UPDRAFT_SKIP("no libdbus or dbus-daemon here");
#else
        Rig r;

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

        const PortalFacts f = r.portal->facts();
        UPDRAFT_COMPARE(f.remoteVersion, 0u);
        REQUIRE(!f.permissions().control.empty());
        PortalGrant g;
        REQUIRE_MESSAGE(r.portal->start(Scope::View, f, "tok", &g, &r.err, 5000) == Portal::Outcome::Ok, r.err);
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
        Rig r;
        const PortalFacts f = r.portal->facts();
        PortalGrant g;
        r.fake.responses["Start"] = 1;
        REQUIRE(r.portal->start(Scope::Control, f, {}, &g, &r.err, 5000) == Portal::Outcome::Refused);
        r.fake.responses["Start"] = 0;
        r.fake.devices = 2; // the person allowed the mouse but not the keyboard
        REQUIRE(r.portal->start(Scope::Control, f, {}, &g, &r.err, 5000) == Portal::Outcome::NoControl);
        r.fake.devices = 3;
        r.fake.refuseTokens = true;
        REQUIRE(r.portal->start(Scope::Control, f, "stale", &g, &r.err, 5000) == Portal::Outcome::Failed);
        REQUIRE(r.portal->start(Scope::Control, f, {}, &g, &r.err, 5000) == Portal::Outcome::Ok);
        r.fake.responses["Start"] = 99; // the dialog stays up until we give up
        std::thread stop(
            [&]
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                r.portal->interrupt();
            });
        REQUIRE(r.portal->start(Scope::Control, f, {}, &g, &r.err, 20000) == Portal::Outcome::Failed);
        stop.join();
        REQUIRE(test::Wait::until(
            [&]
            {
                const auto c = r.fake.last("Close");
                return c && c->path.find("/session/") != std::string::npos;
            }));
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
            Rig r;
            const PortalFacts f = r.portal->facts();
            PortalGrant g;
            REQUIRE_MESSAGE(r.portal->start(Scope::Control, f, {}, &g, &r.err, 5000) == Portal::Outcome::Ok, r.err);
            std::atomic<int> closed{ 0 };
            r.portal->onClosed(
                [&]
                {
                    ++closed;
                });

            if (bus)
            {
                r.bus.stop();
            }
            else
            {
                r.fake.crash();
            }

            REQUIRE(test::Wait::until(
                [&]
                {
                    return closed == 1;
                }));
            REQUIRE(!r.portal->key(30, true));
        }

        Rig r; // and one that dies while its dialog is up
        const PortalFacts f = r.portal->facts();
        r.fake.responses["Start"] = 99;
        PortalGrant g;
        std::thread crash(
            [&]
            {
                test::Wait::until(
                    [&]
                    {
                        return r.fake.last("Start").has_value();
                    });
                r.fake.crash();
            });
        const auto began = Clock::now();
        REQUIRE(r.portal->start(Scope::Control, f, {}, &g, &r.err, 20000) == Portal::Outcome::Failed);
        crash.join();
        REQUIRE(Clock::now() - began < std::chrono::seconds(10));
        REQUIRE_MESSAGE(r.err.find("stopped") != std::string::npos, r.err);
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
