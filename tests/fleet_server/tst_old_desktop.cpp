// The screen of an old computer in the console: the real fleet server with its relay and its port for old systems, the real client code
// in front of a pretended screen, and the console's own end of the session.
#include "../legacy/PretendScreen.h"
#include "OldMembers.h"

#include "updraft/desk/ViewerSession.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/legacy/Desk.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/SealedPost.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

using namespace updraft;
using base::Crypto;
using base::Json;
using base::Text;
using base::Time;
using desk::InputEvent;
using desk::ViewerSession;
using fleet::Command;
using fleet::CommandAction;
using fleet::DesktopGrant;
using legacy::Cli;
using test::OldPc;

class TstOldDesktop
{
    static Json on(bool control, bool ask = true)
    {
        return Json().set("enabled", true).set("control", control).set("ask", ask);
    }

    // The server, and the console in front of whatever machine there is.
    struct Console : test::OrdersBench
    {
        std::string expectedKey;
        std::string relayUrl = "wss://fleet.example.com:8445";
        std::vector<desk::Codec> codecs;
        bool lighter = false;
        std::function<void(const std::string&)> pointer =
            [](const std::string&) {}; // what a lighter session says of it
        std::unique_ptr<ViewerSession> v;

        std::mutex lock;
        std::condition_variable changed;
        std::string ended, code;
        ViewerSession::Shown shown;
        std::vector<std::string> notices;
        std::optional<desk::Messages::Welcome> welcome;
        bool known = false;

        Console() { relay(); }

        ~Console() { v.reset(); }

        void joined()
        {
            machine = this->OldBench::machine().machine;
            expectedKey = this->OldBench::machine().key;
        }

        void relay() // the server once more, with a relay
        {
            s.reset();
            s = std::make_unique<test::AccountsServer>(tokens);
            s->options().updates.folder = updates;
            s->options().rootFile = rootFile;
            s->options().approver = { approveAs, keys };
            s->options().oldClientsPort = 0;
            s->options().desk.on = true;
            s->start();
        }

        Command desktop(DesktopGrant::Scope scope, const std::string& viewerKey)
        {
            Command c = command(CommandAction::Desktop);
            c.expires = c.issued + std::chrono::hours(1);
            c.desktop.session = DesktopGrant::newSession();
            c.desktop.viewerKey = viewerKey;
            c.desktop.relay = relayUrl;
            c.desktop.minutes = 30;
            c.desktop.scope = scope;
            return c;
        }

        // The console asks for the session and waits at the relay.
        std::string view(DesktopGrant::Scope scope)
        {
            ViewerSession::Options o;
            o.keys = desk::Handshake::KeyPair::make();
            const Command c = desktop(scope, o.keys.publicKey);
            const std::string id = send(c);
            const auto t = post("/admin/desk/ticket", Json().set("session", c.desktop.session));
            REQUIRE_MESSAGE(t.status == 200, t.text);
            o.session = c.desktop.session;
            o.machineId = machine;
            o.expectedKey = expectedKey;
            o.codecs = codecs;
            o.lighter = lighter;
            desk_net::RelayLink::Options l;
            l.url = "ws://127.0.0.1:" + std::to_string(s->server().port());
            l.session = c.desktop.session;
            l.role = desk_net::RelayLink::Role::Viewer;
            l.ticket = t.body["ticket"].asString();
            v = std::make_unique<ViewerSession>(std::make_unique<desk_net::RelayLink>(l), o, events());
            v->start();
            return id;
        }

        ViewerSession::Events events()
        {
            ViewerSession::Events e;
            e.answered = [this](const std::string&, const std::string& c, bool k)
            {
                set(
                    [&]
                    {
                        code = c;
                        known = k;
                    });
            };

            e.welcome = [this](const desk::Messages::Welcome& w)
            {
                set(
                    [&]
                    {
                        welcome = w;
                    });
            };

            e.picture = [this](const ViewerSession::Shown& p)
            {
                set(
                    [&]
                    {
                        shown = p;
                    });
            };

            e.pointerLook = [this](const std::shared_ptr<const desk::Pointer::Look>& l)
            {
                pointer("look " + std::to_string(l->image->width()) + "x" + std::to_string(l->image->height()) +
                        " points at " + std::to_string(l->hotX) + "," + std::to_string(l->hotY));
            };

            e.pointerAt = [this](const desk::Messages::PointerAt& p)
            {
                pointer("at " + std::to_string(p.x) + " " + std::to_string(p.y) + (p.visible ? "" : " hidden"));
            };

            e.notice = [this](const std::string& n)
            {
                set(
                    [&]
                    {
                        notices.push_back(n);
                    });
            };

            e.ended = [this](const std::string& r)
            {
                set(
                    [&]
                    {
                        ended = r;
                    });
            };

            return e;
        }

        template <class F>
        bool until(F f)
        {
            std::unique_lock l(lock);
            return changed.wait_for(l, std::chrono::seconds(15), f);
        }

        static bool soon(const std::function<bool()>& f) { return test::Wait::waitFor(f, 15000); }

        template <class F>
        void set(F f)
        {
            {
                const std::lock_guard l(lock);
                f();
            }

            changed.notify_all();
        }
    };

    struct Bench : Console
    {
        test::PretendScreen screen;
        OldPc pc;
        std::thread client;

        explicit Bench(const Json& desktop = on(true))
            : pc(*this, "OLDPC", OldBench::code(), Json().set("desktop", desktop))
        {
            pc.m.shown = &screen;
            REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
            joined();
        }

        ~Bench()
        {
            v.reset();

            if (client.joinable())
            {
                client.join();
            }
        }

        void check()
        {
            client = std::thread(
                [this]
                {
                    pc.run();
                });
        } // somebody looks for updates on the old computer

        std::string wait() // until that is done
        {
            client.join();
            return pc.fact("Last command");
        }

        bool shows(int x, int y)
        {
            const std::uint32_t want = screen.pixel(x, y);
            return until(
                [&]
                {
                    if (!shown.image)
                    {
                        return false;
                    }

                    const auto* p = shown.image->pixels() + y * shown.image->stride() + x * 4;
                    return (std::uint32_t(p[2]) << 16 | std::uint32_t(p[1]) << 8 | p[0]) == want;
                });
        }
    };

    // The console's part in a trial with a real old system: what is written into a file is done, line by line.
    class Trial
    {
    public:
        Trial(Console& c, std::string steps, std::string results)
            : m_console(c),
              m_steps(std::move(steps)),
              m_results(std::move(results))
        {}

        void run()
        {
            std::size_t done = 0;
            for (bool on = true; on;)
            {
                const auto lines = Text::split(base::Fs::readFile(m_steps, 1 << 20).value_or(""), '\n');
                for (; on && done + 1 < lines.size(); ++done)
                {
                    on = step(lines[done]);
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }

    private:
        static fleet::MouseButton left() { return fleet::MouseButton::Left; }

        bool step(const std::string& line)
        {
            const auto w = Text::split(line, ' ');
            const auto n = [&](std::size_t i)
            {
                return i < w.size() ? std::atof(w[i].c_str()) : 0;
            };

            ViewerSession* v = m_console.v.get();

            if (w[0] == "stop")
            {
                return false;
            }

            if (w[0] == "codec")
            {
                m_console.codecs = { w.at(1) == "tiles" ? desk::Codec::Tiles : desk::Codec::H264 };
            }
            else if (w[0] == "lighter")
            {
                lighter();
            }
            else if (w[0] == "ask")
            {
                begin(w.size() > 1 && w[1] == "control" ? DesktopGrant::Scope::Control : DesktopGrant::Scope::View);
            }
            else if (w[0] == "wait")
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(int(n(1))));
            }
            else if (w[0] == "result")
            {
                say("result " + m_console.result(m_id) + " | " + Console::text(m_console.read(m_id, m_console.kim)));
            }
            else if (!v)
            {
                say("no session");
            }
            else if (w[0] == "shot")
            {
                shot(w.at(1));
            }
            else if (w[0] == "move")
            {
                v->send(at(n(1), n(2)));
            }
            else if (w[0] == "down" || w[0] == "up")
            {
                v->send(InputEvent::press(w.size() > 1 ? fleet::MouseButton::Right : left(), w[0] == "down"));
            }
            else if (w[0] == "click")
            {
                v->send(at(n(1), n(2)));
                v->send(InputEvent::press(left(), true));
                v->send(InputEvent::press(left(), false));
            }
            else if (w[0] == "drag")
            {
                drag(n(1), n(2), n(3), n(4));
            }
            else if (w[0] == "type")
            {
                v->send(InputEvent::type(line.substr(5)));
            }
            else if (w[0] == "key")
            {
                press(w);
            }
            else if (w[0] == "end")
            {
                v->end();
            }

            say("done " + line);
            return true;
        }

        void lighter()
        {
            m_console.lighter = true;
            m_console.pointer = [this](const std::string& what)
            {
                say("pointer " + what);
            };
        }

        void begin(DesktopGrant::Scope scope)
        {
            while (m_console.machines().size() == 0)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }

            m_console.joined();
            m_console.set(
                [&]
                {
                    m_console.shown = {};
                    m_console.ended.clear();
                    m_console.code.clear();
                });
            m_id = m_console.view(scope);
        }

        InputEvent at(double x, double y)
        {
            const std::lock_guard l(m_console.lock);
            const auto& i = m_console.shown.image;
            return i ? InputEvent::move(0, x / (i->width() - 1), y / (i->height() - 1)) : InputEvent::move(0, 0, 0);
        }

        void drag(double x, double y, double toX, double toY)
        {
            m_console.v->send(at(x, y));
            m_console.v->send(InputEvent::press(left(), true));

            for (int i = 1; i <= 20; ++i)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                m_console.v->send(at(x + (toX - x) * i / 20, y + (toY - y) * i / 20));
            }

            m_console.v->send(InputEvent::press(left(), false));
        }

        void press(const std::vector<std::string>& usages) // all of them together
        {
            for (std::size_t i = 1; i < usages.size(); ++i)
            {
                m_console.v->send(InputEvent::key(std::uint16_t(std::stoi(usages[i], nullptr, 16)), true));
            }

            for (std::size_t i = usages.size(); --i > 0;)
            {
                m_console.v->send(InputEvent::key(std::uint16_t(std::stoi(usages[i], nullptr, 16)), false));
            }
        }

        void shot(const std::string& name)
        {
            const std::lock_guard l(m_console.lock);
            const auto image = m_console.shown.image;
            say("code " + m_console.code + (m_console.known ? " known" : "") + " ended '" + m_console.ended +
                "' notices " + Text::join(m_console.notices, ","));

            if (!image)
            {
                return;
            }

            say(desk::Codecs::name(m_console.shown.codec) +
                (m_console.welcome && m_console.welcome->pointerApart ? ", pointer apart" : ""));
            std::string ppm = "P6 " + std::to_string(image->width()) + " " + std::to_string(image->height()) + " 255\n";

            for (int y = 0; y < image->height(); ++y)
            {
                for (int x = 0; x < image->width(); ++x)
                {
                    const auto* p = image->pixels() + y * image->stride() + x * 4;
                    ppm += { char(p[2]), char(p[1]), char(p[0]) };
                }
            }

            REQUIRE(base::Fs::writeFileAtomic(m_results + "/" + name + ".ppm", ppm));
        }

        static void say(const std::string& s) { std::fprintf(stderr, "%s\n", s.c_str()); }

        Console& m_console;
        std::string m_steps, m_results, m_id;
    };

public:
    void aWholeSession()
    {
        Bench b;
        b.pc.line.clear();
        const std::string id = b.view(DesktopGrant::Scope::Control);
        b.check();
        REQUIRE_MESSAGE(b.shows(199, 129), b.ended);
        REQUIRE((b.known && b.v->trusted()));

        {
            const std::scoped_lock l(b.lock, b.screen.lock);
            UPDRAFT_COMPARE(b.screen.banner.code, b.code); // the same six digits on both screens
            UPDRAFT_COMPARE(b.screen.asked.at(0),
                            std::string(b.screen.banner.who + " wants to see and control this screen"));
            REQUIRE((Text::contains(b.screen.banner.who, "Kim") && b.screen.visible && b.screen.banner.minutes == 30));
            REQUIRE((b.welcome->scope == desk::Scope::Control && b.shown.codec == desk::Codec::RunTiles));
        }

        b.screen.set(5, 5, 201);
        REQUIRE(b.shows(5, 5));

        b.v->send(InputEvent::move(0, 0.5, 0.25));
        b.v->send(InputEvent::press(fleet::MouseButton::Left, true));
        b.v->send(InputEvent::press(fleet::MouseButton::Left, false));
        b.v->send(InputEvent::type("the door code is 4711"));
        b.v->send(InputEvent::key(4, true));
        REQUIRE(Bench::soon(
            [&]
            {
                return b.screen.inputs().size() == 5;
            }));
        const auto in = b.screen.inputs();
        REQUIRE((in[0].kind == InputEvent::Kind::Move && in[3].text == "the door code is 4711" && in[4].usage == 4));

        b.v->end();
        const std::string last = b.wait();
        REQUIRE_MESSAGE(Text::contains(last, "desktop by Kim: applied (ended-by-viewer)"), last);
        REQUIRE((b.screen.holdsNothing() && !b.screen.visible));
        UPDRAFT_COMPARE(b.result(id), std::string("applied ended-by-viewer"));
        const Json page = b.read(id, b.kim);
        const std::string said = Bench::text(page);
        REQUIRE_MESSAGE((Text::contains(said, "the viewer ended it") &&
                         Text::contains(said, "typed 21 characters, 1 key press, 1 click")),
                        said);

        for (const std::string& there : { b.pc.line, page.dump(), b.pc.state().dump() })
        {
            REQUIRE(!Text::contains(there, "door code")); // no digits: ciphertext can hold any four by chance
        }

        REQUIRE(!Text::contains(b.pc.line, "/v1/desk/")); // not even what it is about can be read on the way

        // The next one, and the person ends it.
        const std::string next = b.view(DesktopGrant::Scope::View);
        b.set(
            [&]
            {
                b.shown = {};
                b.ended.clear();
            });
        b.check();
        REQUIRE_MESSAGE(b.shows(100, 100), b.ended);
        const std::size_t before = b.screen.inputs().size();
        b.v->send(InputEvent::key(5, true));
        REQUIRE(b.until(
            [&]
            {
                return !b.notices.empty();
            }));
        UPDRAFT_COMPARE(b.notices.at(0), std::string("view-only"));
        UPDRAFT_COMPARE(b.screen.inputs().size(), before);

        {
            const std::lock_guard l(b.screen.lock);
            b.screen.endUsed = true;
        }

        REQUIRE(b.until(
            [&]
            {
                return !b.ended.empty();
            }));
        UPDRAFT_COMPARE(b.ended, std::string("ended-here"));
        b.wait();
        UPDRAFT_COMPARE(b.result(next), std::string("applied ended-here"));
    }

    void thePersonAndTheOwnerDecide()
    {
        const auto asks =
            [](const Json& desktop, DesktopGrant::Scope scope, const std::function<void(Bench&)>& with = {})
        {
            Bench b(desktop);

            if (with)
            {
                with(b);
            }

            const std::string id = b.send(b.desktop(scope, Crypto::randomBytes(32)));
            b.pc.run();
            REQUIRE((!b.screen.visible && b.screen.reads == 0));
            return b.result(id) + (b.screen.asked.empty() ? "" : ", asked");
        };

        const auto see = DesktopGrant::Scope::View, control = DesktopGrant::Scope::Control;
        using Answer = legacy::Screen::Answer;
        UPDRAFT_COMPARE(asks(Json::Object{}, see), std::string("refused desktop-off"));
        UPDRAFT_COMPARE(asks(on(false), control), std::string("refused control-off"));
        UPDRAFT_COMPARE(asks(on(true), see,
                             [](Bench& b)
                             {
                                 b.screen.answer = Answer::Denied;
                             }),
                        std::string("refused denied, asked"));
        UPDRAFT_COMPARE(asks(on(true), control,
                             [](Bench& b)
                             {
                                 b.screen.answer = Answer::Silent;
                             }),
                        std::string("refused no-answer, asked"));
        UPDRAFT_COMPARE(asks(on(true), see,
                             [](Bench& b)
                             {
                                 b.screen.trouble = "locked";
                             }),
                        std::string("refused locked"));
        UPDRAFT_COMPARE(asks(on(true), control,
                             [](Bench& b)
                             {
                                 b.screen.noControl = "control-unsupported";
                             }),
                        std::string("refused control-unsupported"));
        UPDRAFT_COMPARE(asks(on(true), see,
                             [](Bench& b)
                             {
                                 b.pc.m.shown = nullptr;
                             }),
                        std::string("refused view-unsupported"));
    }

    // The serial is written down before anything else happens, so a key that is worked out from it is used once.
    void aRepeatedCommandGetsNoKey()
    {
        Bench b(on(true, false));
        b.view(DesktopGrant::Scope::View);
        b.check();
        REQUIRE_MESSAGE(b.shows(10, 10), b.ended);
        b.v->end();
        b.wait();
        const Json envelopes = Json(Json::Array
        {
            *Json::parse(
            fleet::CommandSigner::sign(b.desktop(DesktopGrant::Scope::View, Crypto::randomBytes(32)), b.kim))
        });
        std::string why;
        const legacy::Paths paths = b.pc.m.paths();
        const auto config = legacy::Config::fromJson(b.pc.config(), paths, &why);
        REQUIRE_MESSAGE(config, why);
        auto state = *legacy::State::fromJson(b.pc.state().dump(), &why);
        const Trust trust = b.now();
        legacy::Commands commands(b.pc.m, *config, state, trust, b.machine, b.pc.folder,
                                  [](std::string*)
                                  {
                                      return true;
                                  });
        commands.take(envelopes);
        REQUIRE(commands.waiting());
        int asked = 0;
        const auto run = [&]
        {
            commands.run(
            {
                {},
                {},
                {},
                {},
                {},
                [&](const Command&, const fleet::ApprovedBy&, std::string*)
                {
                    ++asked;

                    return legacy::Commands::Outcome
                    {
                        "applied",
                        ""
                    };
                }
            });
        };

        run();
        commands.take(envelopes);
        REQUIRE(!commands.waiting());
        run();
        UPDRAFT_COMPARE(asked, 1);

        // Nor when somebody forgot to write it down: no serial, no key.
        state.commands.used.clear();
        legacy::Desk again(b.pc.m, config->desktop, state, b.machine);
        const auto v = fleet::CommandVerifier::verify(envelopes[std::size_t(0)].dump(), trust,
                                                      { b.machine, {}, b.pc.m.now(), {}, {} });
        REQUIRE(v.command);
        const auto end = again.run(*v.command, v.approvedBy, "ticket",
                                   [](const std::string&, const Json&, int*, Json*) -> std::string
                                   {
                                       REQUIRE(false);
                                       return {};
                                   });
        UPDRAFT_COMPARE(end.code, std::string("serial"));

        // And a computer whose signatures take so long that the viewer would give up says so before it asks anybody.
        state.commands.used[v.command->account] = v.command->serial;
        const std::size_t before = b.screen.asked.size();
        const auto slow = legacy::Desk(b.pc.m, config->desktop, state, b.machine, 13)
                              .run(*v.command, v.approvedBy, "ticket",
                                   [](const std::string&, const Json&, int*, Json*) -> std::string
                                   {
                                       REQUIRE(false);
                                       return {};
                                   });
        REQUIRE((slow.outcome == "refused" && slow.code == "view-unsupported" &&
                 slow.detail.find("13 seconds") != std::string::npos));
        UPDRAFT_COMPARE(b.screen.asked.size(), before);
    }

    // UPDRAFT_OLD_DESKTOP=<folder> UPDRAFT_PLATFORM=macos9-ppc: writes config.jsn for the client there and the port of the server
    // into "port", then does what is added to "steps" (Trial::step), with its pictures beside it. The client's machine finds the server at 10.0.2.100.
    void aRealOldSystem()
    {
        const char* folder = std::getenv("UPDRAFT_OLD_DESKTOP");

        if (!folder)
        {
            return;
        }

        const std::string at = folder, server = "http://10.0.2.100";
        Console c;
        const char* ask = std::getenv("UPDRAFT_ASK");
        const Json config = Json()
                                .set("root_certificate", Crypto::toBase64(c.fleet.root.front().der()))
                                .set("source", Json().set("url", server + "/updates"))
                                .set("proxy", "none")
                                .set("report", Json().set("url", server).set("commands", true))
                                .set("enrol_code", c.OldBench::code())
                                .set("desktop", on(true, ask != nullptr));
        REQUIRE((base::Fs::writeFileAtomic(at + "/config.jsn", config.dump()) &&
                 base::Fs::writeFileAtomic(at + "/steps", "") &&
                 base::Fs::writeFileAtomic(at + "/port", std::to_string(c.s->server().oldClientsPort()))));
        Trial(c, at + "/steps", at).run();
    }

    // UPDRAFT_DESK_TRIAL=<folder>: the same for a machine with the ordinary agent and `desktop.unattended`. Writes agent.json for a machine-wide agent
    // that reaches this server's port ("port") at its own 127.0.0.1, through a tunnel. Then "steps", as above.
    void aRealMachineNobodySitsAt()
    {
        const char* folder = std::getenv("UPDRAFT_DESK_TRIAL");

        if (!folder)
        {
            return;
        }

        Console c;
        const std::string at = folder, port = std::to_string(c.s->server().port()), server = "http://127.0.0.1:" + port;
        c.relayUrl = "ws://127.0.0.1:" + port;
        const auto code = *EnrolCode::from(Crypto::randomBytes(EnrolCode::kHalf), c.sam);
        REQUIRE(c.post("/admin/enrolment/codes", Json()
                                                     .set("hash", code.hash())
                                                     .set("uses", 5)
                                                     .set("until", Time::toIso(Time::now() + std::chrono::hours(24))))
                    .status == 200);
        const Json config =
            Json()
                .set("root_certificate", Crypto::toBase64(c.fleet.root.front().der()))
                .set("scope", "system")
                .set("ipc_name", "IPC")
                .set("state_dir", "STATE")
                .set("source", Json().set("kind", "https").set("url", server + "/updates"))
                .set("check_interval_minutes", 1)
                .set("enrol_code", code.text())
                .set("report", Json().set("url", server + "/v1/report").set("commands", true).set("live", true))
                .set("desktop", on(true).set("unattended", true));
        REQUIRE((base::Fs::writeFileAtomic(at + "/agent.json", config.dump()) &&
                 base::Fs::writeFileAtomic(at + "/steps", "") && base::Fs::writeFileAtomic(at + "/port", port)));
        Trial(c, at + "/steps", at).run();
    }

    // A console from before these pictures; and a computer nobody vouched for, whose viewer waits for a person to compare the digits.
    void codecsAndUnknownComputers()
    {
        Bench b(on(true, false));
        b.codecs = { desk::Codec::Tiles };
        const std::string id = b.view(DesktopGrant::Scope::View);
        b.check();
        b.wait();
        REQUIRE(b.until(
            [&]
            {
                return !b.ended.empty();
            }));
        UPDRAFT_COMPARE(b.result(id), std::string("refused unsupported"));

        b.codecs.clear();
        b.expectedKey.clear();
        b.set(
            [&]
            {
                b.ended.clear();
            });
        b.view(DesktopGrant::Scope::Control);
        b.check();
        REQUIRE_MESSAGE(b.shows(10, 10), b.ended);
        REQUIRE((!b.known && !b.v->trusted()));
        b.v->send(InputEvent::key(4, true));
        b.v->confirm();
        b.v->send(InputEvent::key(5, true));
        REQUIRE(Bench::soon(
            [&]
            {
                return !b.screen.inputs().empty();
            }));
        UPDRAFT_COMPARE(int(b.screen.inputs().at(0).usage), 5);
        b.v->end();
        b.wait();
    }

    // The way through the port for old clients: the same machine, a ticket for that session, and nothing for anybody else.
    void theRelaysDoorForOldClients()
    {
        Bench b;
        const Json me = b.pc.state()["member"];
        const std::string key = *Crypto::fromBase64(me["key"].asString(), 64),
                          server =
                              *Crypto::fromBase64(Json::parse(test::Fetch::run("GET", b.url() + "/v1/old", {}, "").body)
                                                      .value_or(Json())["key"]
                                                      .asString(),
                                                  32);
        std::int64_t counter =
            std::chrono::duration_cast<std::chrono::milliseconds>(Time::now().time_since_epoch()).count() + 60000;
        const auto ask = [&](const std::string& secret, const std::string& path, const Json& body)
        {
            MachineProof p;
            p.machine = b.machine;
            p.run = me["run"].asString();
            p.counter = ++counter;
            const std::string text = body.dump();
            const auto sent = SealedPost::seal(
                { path, p.header({ "POST", path, text }, me["realm"].asString(), secret), text }, secret, server);
            std::string why;
            const auto a = SealedPost::openAnswer(test::Fetch::run("POST", b.url() + "/v1/old", {}, sent->text).body,
                                                  sent->answerKey, &why);
            REQUIRE_MESSAGE(a, why);
            REQUIRE(a->run.empty());
            return a->status;
        };

        const Command c = b.desktop(DesktopGrant::Scope::View, Crypto::randomBytes(32));
        const std::string session = c.desktop.session, path = "/v1/desk/" + session + "/agent", link(32, 'a');
        const auto body = [&](const std::string& ticket)
        {
            return Json()
                .set("link", link)
                .set("ticket", ticket)
                .set("hold", 0)
                .set("parcel", R"({"from":0,"ack":0,"m":["aGVsbG8="]})");
        };

        UPDRAFT_COMPARE(ask(key, path, body("x")), 401);
        b.send(c);
        const std::string ticket = b.s->server().desk().machineTicket(session);
        UPDRAFT_COMPARE(ask(key, path, body("x")), 401);
        UPDRAFT_COMPARE(ask(key, "/v1/desk/" + session + "/viewer", body(ticket)), 404);
        UPDRAFT_COMPARE(ask(key, "/v1/desk/" + DesktopGrant::newSession() + "/agent", body(ticket)), 401);
        UPDRAFT_COMPARE(ask(key, path, Json().set("link", link).set("ticket", ticket)), 400);
        UPDRAFT_COMPARE(ask(key, path, body(ticket).set("link", "no")), 400);
        UPDRAFT_COMPARE(ask(Crypto::generateKeyPair().secretKey, path, body(ticket)),
                        401); // right ticket, wrong computer
        UPDRAFT_COMPARE(ask(key, path, body(ticket)), 200);
        UPDRAFT_COMPARE(ask(key, path, body(ticket).set("link", std::string(32, 'b'))), 409); // the place is taken
        UPDRAFT_COMPARE(ask(key, path, body(ticket)), 200);
        UPDRAFT_COMPARE(
            b.s->call("POST", "/admin/machines/" + b.machine + "/access", b.admin, Json().set("access", "shut")).status,
            200);
        UPDRAFT_COMPARE(ask(key, path, body(ticket)), 403);
    }
};

UPDRAFT_CASE(TstOldDesktop, aWholeSession)
UPDRAFT_CASE(TstOldDesktop, thePersonAndTheOwnerDecide)
UPDRAFT_CASE(TstOldDesktop, aRepeatedCommandGetsNoKey)
UPDRAFT_CASE(TstOldDesktop, aRealMachineNobodySitsAt)
UPDRAFT_CASE(TstOldDesktop, aRealOldSystem)
UPDRAFT_CASE(TstOldDesktop, codecsAndUnknownComputers)
UPDRAFT_CASE(TstOldDesktop, theRelaysDoorForOldClients)
