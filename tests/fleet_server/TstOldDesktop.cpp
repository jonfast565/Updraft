// The screen of an old computer in the console: the real fleet server with its relay and its port for old systems, the
// real client code in front of a pretended screen, and the console's own end of the session.
#include "../legacy/PretendScreen.h"
#include "OldBench.h"
#include "OldPc.h"
#include "OrdersBench.h"
#include "updraft/db/Database.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/ViewerSession.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/legacy/Commands.h"
#include "updraft/legacy/Desk.h"
#include "updraft/model/MachineProof.h"
#include "updraft/model/SealedPost.h"

#include <algorithm>
#include <cmath>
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
        std::string ended;
        std::string code;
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
            Command currentCommand = command(CommandAction::Desktop);
            currentCommand.expires = currentCommand.issued + std::chrono::hours(1);
            currentCommand.desktop.session = DesktopGrant::newSession();
            currentCommand.desktop.viewerKey = viewerKey;
            currentCommand.desktop.relay = relayUrl;
            currentCommand.desktop.minutes = 30;
            currentCommand.desktop.scope = scope;

            return currentCommand;
        }

        // The console asks for the session and waits at the relay.
        std::string view(DesktopGrant::Scope scope)
        {
            ViewerSession::Options options;
            options.keys = desk::Handshake::KeyPair::make();
            const Command command = desktop(scope, options.keys.publicKey);
            const std::string id = send(command);
            const auto answer = post("/admin/desk/ticket", Json().set("session", command.desktop.session));

            REQUIRE_MESSAGE(answer.status == 200, answer.text);
            options.session = command.desktop.session;
            options.machineId = machine;
            options.expectedKey = expectedKey;
            options.codecs = codecs;
            options.lighter = lighter;

            desk_net::RelayLink::Options otherOptions;
            otherOptions.url = "ws://127.0.0.1:" + std::to_string(s->server().port());
            otherOptions.session = command.desktop.session;
            otherOptions.role = desk_net::RelayLink::Role::Viewer;
            otherOptions.ticket = answer.body["ticket"].asString();

            v = std::make_unique<ViewerSession>(std::make_unique<desk_net::RelayLink>(otherOptions), options, events());
            v->start();
            return id;
        }

        ViewerSession::Events events()
        {
            ViewerSession::Events currentEvents;

            currentEvents.answered = [this](const std::string&, const std::string& c, bool k)
            {
                const auto key = [&]
                {
                    code = c;
                    known = k;
                };

                set(key);
            };

            currentEvents.welcome = [this](const desk::Messages::Welcome& w)
            {
                const auto key = [&]
                {
                    welcome = w;
                };

                set(key);
            };

            currentEvents.picture = [this](const ViewerSession::Shown& p)
            {
                const auto key = [&]
                {
                    shown = p;
                };

                set(key);
            };

            currentEvents.pointerLook = [this](const std::shared_ptr<const desk::Pointer::Look>& l)
            {
                pointer("look " + std::to_string(l->image->width()) + "x" + std::to_string(l->image->height()) +
                        " points at " + std::to_string(l->hotX) + "," + std::to_string(l->hotY));
            };

            currentEvents.pointerAt = [this](const desk::Messages::PointerAt& p)
            {
                pointer("at " + std::to_string(p.x) + " " + std::to_string(p.y) + (p.visible ? "" : " hidden"));
            };

            currentEvents.notice = [this](const std::string& n)
            {
                const auto key = [&]
                {
                    notices.push_back(n);
                };

                set(key);
            };

            currentEvents.macro = [this](const desk::Messages::MacroState& m)
            {
                pointer("macro " + std::string(m.running ? "running" : "over: " + m.reason) + ", steps " +
                        std::to_string(m.steps));
            };

            currentEvents.ended = [this](const std::string& r)
            {
                const auto key = [&]
                {
                    ended = r;
                };

                set(key);
            };

            return currentEvents;
        }

        template <class F>
        bool until(F f)
        {
            std::unique_lock guard(lock);

            return changed.wait_for(guard, std::chrono::seconds(15), f);
        }

        static bool soon(const std::function<bool()>& f) { return test::Wait::waitFor(f, 15000); }

        template <class F>
        void set(F f)
        {
            {
                const std::lock_guard guard(lock);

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
            const auto work = [this]
            {
                pc.run();
            };

            client = std::thread(work);
        } // somebody looks for updates on the old computer

        std::string wait() // until that is done
        {
            client.join();
            return pc.fact("Last command");
        }

        bool shows(int x, int y)
        {
            const std::uint32_t want = screen.pixel(x, y);

            const auto done = [&]
            {
                if (!shown.image)
                {
                    return false;
                }

                const auto* p = shown.image->pixels() + y * shown.image->stride() + x * 4;

                return (std::uint32_t(p[2]) << 16 | std::uint32_t(p[1]) << 8 | p[0]) == want;
            };

            return until(done);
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
            const auto parts = Text::split(line, ' ');

            const auto one = [&](std::size_t i)
            {
                return i < parts.size() ? std::atof(parts[i].c_str()) : 0;
            };

            ViewerSession* session = m_console.v.get();

            if (parts[0] == "take" || parts[0] == "give")
            {
                session ? session->control(parts[0] == "take") : void();
                say("done " + line);
                return true;
            }

            if (parts[0] == "stop")
            {
                return false;
            }

            if (parts[0] == "codec")
            {
                m_console.codecs = { parts.at(1) == "tiles" ? desk::Codec::Tiles : desk::Codec::H264 };
            }
            else if (parts[0] == "lighter")
            {
                lighter();
            }
            else if (parts[0] == "ask")
            {
                begin(parts.size() > 1 && parts[1] == "control" ? DesktopGrant::Scope::Control
                                                                : DesktopGrant::Scope::View);
            }
            else if (parts[0] == "restart")
            {
                joins();
                m_id = m_console.send(m_console.command(fleet::CommandAction::Restart));
            }
            else if (parts[0] == "after") // so many seconds at most, for the end of the last command
            {
                after(one(1));
            }
            else if (parts[0] == "wait")
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(int(one(1))));
            }
            else if (parts[0] == "result")
            {
                say("result " + m_console.result(m_id) + " | " + Console::text(m_console.read(m_id, m_console.kim)));
            }
            else if (!session)
            {
                say("no session");
            }
            else if (parts[0] == "shot")
            {
                shot(parts.at(1));
            }
            else if (parts[0] == "move")
            {
                session->send(at(one(1), one(2)));
            }
            else if (parts[0] == "down" || parts[0] == "up")
            {
                session->send(
                    InputEvent::press(parts.size() > 1 ? fleet::MouseButton::Right : left(), parts[0] == "down"));
            }
            else if (parts[0] == "click")
            {
                session->send(at(one(1), one(2)));
                session->send(InputEvent::press(left(), true));
                session->send(InputEvent::press(left(), false));
            }
            else if (parts[0] == "rate")
            {
                rate(int(one(1)), one(2), one(3), parts.size() > 4);
            }
            else if (parts[0] == "drag")
            {
                drag(one(1), one(2), one(3), one(4));
            }
            else if (parts[0] == "type")
            {
                session->send(InputEvent::type(line.substr(5)));
            }
            else if (parts[0] == "key")
            {
                press(parts);
            }
            else if (parts[0] == "macro") // its JSON behind it, or nothing: stops the one that plays
            {
                parts.size() > 1 ? session->playMacro(line.substr(6)) : session->stopMacro();
            }
            else if (parts[0] == "end")
            {
                session->end();
            }

            say("done " + line);
            return true;
        }

        // Moves the pointer about at this place for so many milliseconds, and says how many pictures came, and how long
        // after a movement the next one did. `steadily`: as a hand does, else one at a time. Without the button: an old
        // Mac gives no other program a turn while it is down.
        void rate(int milliseconds, double x, double y, bool steadily)
        {
            using Clock = std::chrono::steady_clock;

            const auto since = [](Clock::time_point t)
            {
                return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
            };

            const auto frame = [this]
            {
                const std::lock_guard guard(m_console.lock);

                return m_console.shown.frame;
            };

            ViewerSession& session = *m_console.v;

            session.send(at(x, y));
            std::this_thread::sleep_for(std::chrono::milliseconds(400));

            std::vector<double> gaps;
            std::vector<double> delays;
            const auto start = Clock::now();
            auto last = start;
            auto moved = start;
            bool open = false;
            std::uint32_t seen = frame();
            const std::uint32_t first = seen;

            for (int i = 0; since(start) < milliseconds;)
            {
                if (steadily ? since(moved) >= 16 : !open)
                {
                    const double turn = i++ * 0.15;

                    session.send(at(x + 60 * std::sin(turn), y + 60 - 60 * std::cos(turn)));
                    moved = Clock::now();
                    open = true;
                }

                if (const std::uint32_t now = frame(); now != seen)
                {
                    seen = now;
                    gaps.push_back(since(last));
                    last = Clock::now();

                    if (std::exchange(open, false))
                    {
                        delays.push_back(since(moved));
                    }
                }

                open = open && since(moved) < 500;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }

            say("rate " + std::to_string(gaps.size() * 1000.0 / since(start)) + " pictures a second, numbered " +
                std::to_string(seen - first) + "; between two " + spread(gaps) + "; after a movement " +
                spread(delays));
        }

        static std::string spread(std::vector<double> v)
        {
            if (v.empty())
            {
                return "none";
            }

            std::ranges::sort(v);

            return std::to_string(int(v[v.size() / 2])) + " ms, nine of ten within " +
                   std::to_string(int(v[v.size() * 9 / 10])) + " ms";
        }

        void lighter()
        {
            m_console.lighter = true;

            m_console.pointer = [](const std::string& what)
            {
                say("pointer " + what);
            };
        }

        void joins()
        {
            while (m_console.machines().size() == 0)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }

            m_console.joined();
        }

        void after(double seconds)
        {
            const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
            std::string said;
            while (std::chrono::steady_clock::now() < until)
            {
                if (const std::string now = m_console.result(m_id); now != said)
                {
                    said = now;
                    say("now " + said);
                }

                if (said != "nothing" && said != "applied queued" && !said.starts_with("running"))
                {
                    return;
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(300));
            }
        }

        void begin(DesktopGrant::Scope scope)
        {
            joins();

            const auto key = [&]
            {
                m_console.shown = {};
                m_console.ended.clear();
                m_console.code.clear();
            };

            m_console.set(key);
            m_id = m_console.view(scope);
        }

        InputEvent at(double x, double y)
        {
            const std::lock_guard guard(m_console.lock);
            const auto& image = m_console.shown.image;

            return image ? InputEvent::move(0, x / (image->width() - 1), y / (image->height() - 1))
                         : InputEvent::move(0, 0, 0);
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
            const std::lock_guard guard(m_console.lock);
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
        std::string m_steps;
        std::string m_results;
        std::string m_id;
    };

public:
    void aWholeSession()
    {
        Bench bench;

        bench.pc.line.clear();

        const std::string id = bench.view(DesktopGrant::Scope::Control);

        bench.check();
        REQUIRE_MESSAGE(bench.shows(199, 129), bench.ended);
        REQUIRE((bench.known && bench.v->trusted()));

        {
            const std::scoped_lock guard(bench.lock, bench.screen.lock);

            UPDRAFT_COMPARE(bench.screen.banner.code, bench.code); // the same six digits on both screens
            UPDRAFT_COMPARE(bench.screen.asked.at(0),
                            std::string(bench.screen.banner.who + " wants to see and control this screen"));
            REQUIRE((Text::contains(bench.screen.banner.who, "Kim") && bench.screen.visible &&
                     bench.screen.banner.minutes == 30));
            UPDRAFT_COMPARE(bench.screen.banner.what, std::string("see this screen")); // so far
            REQUIRE((bench.welcome->scope == desk::Scope::Control && bench.shown.codec == desk::Codec::RunTiles));
        }

        bench.screen.set(5, 5, 201);
        REQUIRE(bench.shows(5, 5));

        bench.v->control(true); // at any time, without another question

        const auto controls = [&]
        {
            const std::scoped_lock guard(bench.screen.lock);

            return bench.screen.banner.what == "see and control this screen" && bench.screen.asked.size() == 1;
        };

        REQUIRE(Bench::soon(controls));
        bench.v->send(InputEvent::move(0, 0.5, 0.25));
        bench.v->send(InputEvent::press(fleet::MouseButton::Left, true));
        bench.v->send(InputEvent::press(fleet::MouseButton::Left, false));
        bench.v->send(InputEvent::type("the door code is 4711"));
        bench.v->send(InputEvent::key(4, true));

        const auto hasInputs = [&]
        {
            return bench.screen.inputs().size() == 5;
        };

        REQUIRE(Bench::soon(hasInputs));

        const auto in = bench.screen.inputs();

        REQUIRE((in[0].kind == InputEvent::Kind::Move && in[3].text == "the door code is 4711" && in[4].usage == 4));

        bench.v->end();

        const std::string last = bench.wait();

        REQUIRE_MESSAGE(Text::contains(last, "desktop by Kim: applied (ended-by-viewer)"), last);
        REQUIRE((bench.screen.holdsNothing() && !bench.screen.visible));
        UPDRAFT_COMPARE(bench.result(id), std::string("applied ended-by-viewer"));

        const Json page = bench.read(id, bench.kim);
        const std::string said = Bench::text(page);

        REQUIRE_MESSAGE((Text::contains(said, "the viewer ended it") &&
                         Text::contains(said, "typed 21 characters, 1 key press, 1 click")),
                        said);

        for (const std::string& there : { bench.pc.line, page.dump(), bench.pc.state().dump() })
        {
            REQUIRE(!Text::contains(there, "door code")); // no digits: ciphertext can hold any four by chance
        }

        REQUIRE(!Text::contains(bench.pc.line, "/v1/desk/")); // not even what it is about can be read on the way

        // The next one, and the person ends it.
        const std::string next = bench.view(DesktopGrant::Scope::View);

        const auto key = [&]
        {
            bench.shown = {};
            bench.ended.clear();
        };

        bench.set(key);
        bench.check();
        REQUIRE_MESSAGE(bench.shows(100, 100), bench.ended);

        const std::size_t before = bench.screen.inputs().size();

        bench.v->send(InputEvent::key(5, true));

        const auto done = [&]
        {
            return !bench.notices.empty();
        };

        REQUIRE(bench.until(done));
        UPDRAFT_COMPARE(bench.notices.at(0), std::string("view-only"));
        UPDRAFT_COMPARE(bench.screen.inputs().size(), before);

        {
            const std::lock_guard guard(bench.screen.lock);

            bench.screen.endUsed = true;
        }

        const auto hasEnded = [&]
        {
            return !bench.ended.empty();
        };

        REQUIRE(bench.until(hasEnded));
        UPDRAFT_COMPARE(bench.ended, std::string("ended-here"));
        bench.wait();
        UPDRAFT_COMPARE(bench.result(next), std::string("applied ended-here"));
    }

    static std::size_t count(const std::string& in, const std::string& what)
    {
        std::size_t n = 0;

        for (std::size_t at = 0; (at = in.find(what, at)) != std::string::npos; at += what.size())
        {
            ++n;
        }

        return n;
    }

    // It begins with requests, rises to a connection that stays open, and falls back when that breaks. The one in front
    // of the console sees none of it.
    void itRisesAndFallsBack()
    {
        Bench bench;
        const std::string id = bench.view(DesktopGrant::Scope::Control);

        bench.check();
        REQUIRE_MESSAGE(bench.shows(199, 129), bench.ended);
        bench.v->control(true);

        const auto risen = [&]
        {
            return count(bench.pc.line, "101 Switching") == 1;
        };

        REQUIRE(Bench::soon(risen));
        bench.screen.set(5, 5, 90);
        REQUIRE(bench.shows(5, 5));

        // From here on no request is made for a picture or for input.
        const std::size_t asked = count(bench.pc.line, "POST ");

        for (int i = 0; i < 20; ++i)
        {
            bench.screen.set(i, 7, 100 + i);
            REQUIRE(bench.shows(i, 7));
            bench.v->send(InputEvent::move(0, i / 20.0, 0.5));
        }

        const auto hasInputs = [&](std::size_t n)
        {
            return [&bench, n]
            {
                return bench.screen.inputs().size() >= n;
            };
        };

        REQUIRE(Bench::soon(hasInputs(20)));
        UPDRAFT_COMPARE(count(bench.pc.line, "POST "), asked);
        REQUIRE(risen()); // still the same one

        // The line breaks: single requests go on where it was, and nothing came twice.
        bench.pc.m.unplug();
        bench.v->send(InputEvent::key(4, true));
        bench.screen.set(30, 30, 222);
        bench.pc.m.plug();
        REQUIRE_MESSAGE(bench.shows(30, 30), bench.ended);
        REQUIRE(Bench::soon(hasInputs(21)));
        REQUIRE(count(bench.pc.line, "POST ") > asked);
        bench.v->send(InputEvent::key(4, false));
        REQUIRE(Bench::soon(hasInputs(22)));
        UPDRAFT_COMPARE(bench.screen.inputs().size(), std::size_t(22));

        bench.v->end();
        bench.wait();
        UPDRAFT_COMPARE(bench.result(id), std::string("applied ended-by-viewer"));
    }

    void thePersonAndTheOwnerDecide()
    {
        const auto asks =
            [](const Json& desktop, DesktopGrant::Scope scope, const std::function<void(Bench&)>& with = {})
        {
            Bench bench(desktop);

            if (with)
            {
                with(bench);
            }

            const std::string id = bench.send(bench.desktop(scope, Crypto::randomBytes(32)));

            bench.pc.run();
            REQUIRE((!bench.screen.visible && bench.screen.reads == 0));
            return bench.result(id) + (bench.screen.asked.empty() ? "" : ", asked");
        };

        const auto see = DesktopGrant::Scope::View;
        const auto control = DesktopGrant::Scope::Control;
        using Answer = legacy::Screen::Answer;

        UPDRAFT_COMPARE(asks(Json::Object{}, see), std::string("refused desktop-off"));

        const auto denyAsking = [](Bench& b)
        {
            b.screen.answer = Answer::Denied;
        };

        UPDRAFT_COMPARE(asks(on(true), see, denyAsking), std::string("refused denied, asked"));

        const auto staySilent = [](Bench& b)
        {
            b.screen.answer = Answer::Silent;
        };

        UPDRAFT_COMPARE(asks(on(true), control, staySilent), std::string("refused no-answer, asked"));

        const auto lockScreen = [](Bench& b)
        {
            b.screen.trouble = "locked";
        };

        UPDRAFT_COMPARE(asks(on(true), see, lockScreen), std::string("refused locked"));

        const auto hideScreen = [](Bench& b)
        {
            b.pc.m.shown = nullptr;
        };

        UPDRAFT_COMPARE(asks(on(true), see, hideScreen), std::string("refused view-unsupported"));
    }

    // What the owner, the system or the person there doesn't allow leaves a session that sees.
    void controlIsNarrowed()
    {
        const auto whyNot = [](const Json& desktop, const std::function<void(Bench&)>& with)
        {
            Bench bench(desktop);

            with(bench);
            bench.view(DesktopGrant::Scope::Control);
            bench.check();
            REQUIRE_MESSAGE(bench.shows(10, 10), bench.ended);
            bench.v->control(true);
            bench.v->send(InputEvent::key(4, true));

            const auto told = [&]
            {
                return !bench.notices.empty();
            };

            REQUIRE(bench.until(told));
            REQUIRE((bench.screen.inputs().empty() && bench.welcome->scope == desk::Scope::View));
            bench.v->end();
            bench.wait();
            return bench.welcome->whyNot +
                   (bench.screen.asked.empty()
                        ? ""
                        : ": " + bench.screen.asked[0].substr(bench.screen.asked[0].find("wants")));
        };

        const auto as = [](Bench&) {};

        const auto lacking = [](Bench& b)
        {
            b.screen.noControl = "control-unsupported";
        };

        const auto onlySeeing = [](Bench& b)
        {
            b.screen.answer = legacy::Screen::Answer::OnlySeeing;
        };

        UPDRAFT_COMPARE(whyNot(on(false), as), std::string("control-off: wants to see this screen"));
        UPDRAFT_COMPARE(whyNot(on(true), lacking), std::string("control-unsupported: wants to see this screen"));
        UPDRAFT_COMPARE(whyNot(on(true), onlySeeing), std::string("only-see: wants to see and control this screen"));
    }

    // The serial is written down before anything else happens, so a key that is worked out from it is used once.
    void aRepeatedCommandGetsNoKey()
    {
        Bench bench(on(true, false));

        bench.view(DesktopGrant::Scope::View);
        bench.check();
        REQUIRE_MESSAGE(bench.shows(10, 10), bench.ended);
        bench.v->end();
        bench.wait();

        const Json envelopes = Json(Json::Array
        {
            *Json::parse(fleet::CommandSigner::sign(
            bench.desktop(DesktopGrant::Scope::View, Crypto::randomBytes(32)), bench.kim))
        });
        std::string why;
        const legacy::Paths paths = bench.pc.m.paths();
        const auto config = legacy::Config::fromJson(bench.pc.config(), paths, &why);

        REQUIRE_MESSAGE(config, why);

        auto state = *legacy::State::fromJson(bench.pc.state().dump(), &why);
        const Trust trust = bench.now();

        const auto save = [](std::string*)
        {
            return true;
        };

        legacy::Commands commands(bench.pc.m, *config, state, trust, bench.machine, bench.pc.folder, save);

        commands.take(envelopes);
        REQUIRE(commands.waiting());

        int asked = 0;

        const auto run = [&]
        {
            const auto countAsked = [&](const Command&, const fleet::ApprovedBy&, std::string*)
            {
                ++asked;

                return legacy::Commands::Outcome
                {
                    "applied",
                    ""
                };
            };

            commands.run({ {}, {}, {}, {}, {}, countAsked });
        };

        run();
        commands.take(envelopes);
        REQUIRE(!commands.waiting());
        run();
        UPDRAFT_COMPARE(asked, 1);

        // Nor when somebody forgot to write it down: no serial, no key.
        state.commands.used.clear();

        legacy::Desk again(bench.pc.m, config->desktop, state, bench.machine);
        const auto verified = fleet::CommandVerifier::verify(envelopes[std::size_t(0)].dump(), trust,
                                                             { bench.machine, {}, bench.pc.m.now(), {}, {} });

        REQUIRE(verified.command);

        const auto prompt = [](const std::string&, const Json&, int*, Json*) -> std::string
        {
            REQUIRE(false);
            return {};
        };

        const auto end = again.run(*verified.command, verified.approvedBy, "ticket", { prompt, {} });

        UPDRAFT_COMPARE(end.code, std::string("serial"));

        // And a computer whose signatures take so long that the viewer would give up says so before it asks anybody.
        state.commands.used[verified.command->account] = verified.command->serial;

        const std::size_t before = bench.screen.asked.size();

        const auto neverAsked = [](const std::string&, const Json&, int*, Json*) -> std::string
        {
            REQUIRE(false);
            return {};
        };

        const auto slow = legacy::Desk(bench.pc.m, config->desktop, state, bench.machine, 13)
                              .run(*verified.command, verified.approvedBy, "ticket", { neverAsked, {} });

        REQUIRE((slow.outcome == "refused" && slow.code == "view-unsupported" &&
                 slow.detail.find("13 seconds") != std::string::npos));
        UPDRAFT_COMPARE(bench.screen.asked.size(), before);
    }

    // UPDRAFT_OLD_DESKTOP=<folder> UPDRAFT_PLATFORM=macos9-ppc: writes config.jsn for the client there and the port of
    // the server into "port", then does what is added to "steps" (Trial::step), with its pictures beside it. The
    // client's machine finds the server at 10.0.2.100.
    void aRealOldSystem()
    {
        const char* folder = std::getenv("UPDRAFT_OLD_DESKTOP");

        if (!folder)
        {
            return;
        }

        const std::string at = folder;
        const std::string server = "http://10.0.2.100";
        Console console;
        const char* ask = std::getenv("UPDRAFT_ASK");
        const Json config =
            Json()
                .set("root_certificate", Crypto::toBase64(console.fleet.root.front().der()))
                .set("source", Json().set("url", server + "/updates"))
                .set("proxy", "none")
                .set("report", Json().set("url", server).set("commands", true))
                .set("enroll_code", console.OldBench::code())
                .set("restart", Json().set("enabled", true).set("defer_hours", 0).set("warn_minutes", 1))
                .set("desktop", on(true, ask != nullptr));

        REQUIRE((base::Fs::writeFileAtomic(at + "/config.jsn", config.dump()) &&
                 base::Fs::writeFileAtomic(at + "/steps", "") &&
                 base::Fs::writeFileAtomic(at + "/port", std::to_string(console.s->server().oldClientsPort()))));
        Trial(console, at + "/steps", at).run();
    }

    // UPDRAFT_DESK_TRIAL=<folder>: the same for a machine with the ordinary agent and `desktop.unattended`. Writes
    // agent.json for a machine-wide agent that reaches this server's port ("port") at its own 127.0.0.1, through a
    // tunnel. Then "steps", as above.
    void aRealMachineNobodySitsAt()
    {
        const char* folder = std::getenv("UPDRAFT_DESK_TRIAL");

        if (!folder)
        {
            return;
        }

        Console console;
        const std::string at = folder;
        const std::string port = std::to_string(console.s->server().port());
        const std::string server = "http://127.0.0.1:" + port;
        console.relayUrl = "ws://127.0.0.1:" + port;
        const auto code = *EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), console.sam);

        REQUIRE(
            console
                .post("/admin/enrollment/codes", Json()
                                                     .set("hash", code.hash())
                                                     .set("uses", 5)
                                                     .set("until", Time::toIso(Time::now() + std::chrono::hours(24))))
                .status == 200);

        const Json config =
            Json()
                .set("root_certificate", Crypto::toBase64(console.fleet.root.front().der()))
                .set("scope", "system")
                .set("ipc_name", "IPC")
                .set("state_dir", "STATE")
                .set("source", Json().set("kind", "https").set("url", server + "/updates"))
                .set("check_interval_minutes", 1)
                .set("enroll_code", code.text())
                .set("report", Json().set("url", server + "/v1/report").set("commands", true).set("live", true))
                .set("desktop", on(true).set("unattended", true));

        REQUIRE((base::Fs::writeFileAtomic(at + "/agent.json", config.dump()) &&
                 base::Fs::writeFileAtomic(at + "/steps", "") && base::Fs::writeFileAtomic(at + "/port", port)));
        Trial(console, at + "/steps", at).run();
    }

    // A console from before these pictures; and a computer nobody vouched for, whose viewer waits for a person to
    // compare the digits.
    void codecsAndUnknownComputers()
    {
        Bench bench(on(true, false));
        bench.codecs = { desk::Codec::Tiles };
        const std::string id = bench.view(DesktopGrant::Scope::View);

        bench.check();
        bench.wait();

        const auto done = [&]
        {
            return !bench.ended.empty();
        };

        REQUIRE(bench.until(done));
        UPDRAFT_COMPARE(bench.result(id), std::string("refused unsupported"));

        bench.codecs.clear();
        bench.expectedKey.clear();

        const auto key = [&]
        {
            bench.ended.clear();
        };

        bench.set(key);
        bench.view(DesktopGrant::Scope::Control);
        bench.check();
        REQUIRE_MESSAGE(bench.shows(10, 10), bench.ended);
        REQUIRE((!bench.known && !bench.v->trusted()));
        bench.v->control(true);
        bench.v->send(InputEvent::key(4, true));
        bench.v->confirm();
        bench.v->control(true);
        bench.v->send(InputEvent::key(5, true));

        const auto hasInput = [&]
        {
            return !bench.screen.inputs().empty();
        };

        REQUIRE(Bench::soon(hasInput));
        UPDRAFT_COMPARE(int(bench.screen.inputs().at(0).usage), 5);
        bench.v->end();
        bench.wait();
    }

    // The way through the port for old clients: the same machine, a ticket for that session, and nothing for anybody
    // else.
    void theRelaysDoorForOldClients()
    {
        Bench bench;
        const Json me = bench.pc.state()["member"];
        const std::string key = *Crypto::fromBase64(me["key"].asString(), 64);
        const std::string server =
            *Crypto::fromBase64(Json::parse(test::Fetch::run("GET", bench.url() + "/v1/old", {}, "").body)
                                    .value_or(Json())["key"]
                                    .asString(),
                                32);
        std::int64_t counter =
            std::chrono::duration_cast<std::chrono::milliseconds>(Time::now().time_since_epoch()).count() + 60000;

        const auto ask = [&](const std::string& secret, const std::string& path, const Json& body)
        {
            MachineProof proof;
            proof.machine = bench.machine;
            proof.run = me["run"].asString();
            proof.counter = ++counter;
            const std::string text = body.dump();
            const auto sent = SealedPost::seal(
                { path, proof.header({ "POST", path, text }, me["realm"].asString(), secret), text }, secret, server);
            std::string why;
            const auto answer = SealedPost::openAnswer(
                test::Fetch::run("POST", bench.url() + "/v1/old", {}, sent->text).body, sent->answerKey, &why);

            REQUIRE_MESSAGE(answer, why);
            REQUIRE(answer->run.empty());
            return answer->status;
        };

        const Command command = bench.desktop(DesktopGrant::Scope::View, Crypto::randomBytes(32));
        const std::string session = command.desktop.session;
        const std::string path = "/v1/desk/" + session + "/agent";
        const std::string link(32, 'a');

        const auto body = [&](const std::string& ticket)
        {
            return Json()
                .set("link", link)
                .set("ticket", ticket)
                .set("hold", 0)
                .set("parcel", R"({"from":0,"ack":0,"m":["aGVsbG8="]})");
        };

        UPDRAFT_COMPARE(ask(key, path, body("x")), 401);
        bench.send(command);

        const std::string ticket = bench.s->server().desk().machineTicket(session);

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
        UPDRAFT_COMPARE(bench.s
                            ->call("POST", "/admin/machines/" + bench.machine + "/access", bench.admin,
                                   Json().set("access", "shut"))
                            .status,
                        200);
        UPDRAFT_COMPARE(ask(key, path, body(ticket)), 403);
    }

    // The console has its button off. Whoever asks all the same hears no at once, and so they do where the server lets
    // it through.
    void thereIsNoTerminal()
    {
        Bench bench;

        const auto terminal = [&bench]
        {
            Command c = bench.command(CommandAction::Terminal);
            c.terminal.session = DesktopGrant::newSession();
            c.terminal.viewerKey = Crypto::keyPairFrom(std::string(32, 'v')).publicKey;
            c.terminal.relay = bench.relayUrl;
            c.terminal.minutes = 30;

            return c;
        };

        const auto answer =
            bench.post("/admin/commands", *Json::parse(fleet::CommandSigner::sign(terminal(), bench.kim)));

        UPDRAFT_COMPARE(answer.status, 400);
        REQUIRE_MESSAGE(base::Text::contains(answer.text, "too old"), answer.text);

        std::string why;
        const auto db = db::Database::open("sqlite://" + bench.tokens, &why);

        REQUIRE_MESSAGE(db, why);
        REQUIRE(db->execute("DELETE FROM machine_lacks")); // a server that doesn't know it

        const std::string id = bench.send(terminal());

        bench.pc.run();
        UPDRAFT_COMPARE(bench.result(id), std::string("refused old-system"));
    }
};

UPDRAFT_CASE(TstOldDesktop, thereIsNoTerminal)
UPDRAFT_CASE(TstOldDesktop, aWholeSession)
UPDRAFT_CASE(TstOldDesktop, itRisesAndFallsBack)
UPDRAFT_CASE(TstOldDesktop, thePersonAndTheOwnerDecide)
UPDRAFT_CASE(TstOldDesktop, controlIsNarrowed)
UPDRAFT_CASE(TstOldDesktop, aRepeatedCommandGetsNoKey)
UPDRAFT_CASE(TstOldDesktop, aRealMachineNobodySitsAt)
UPDRAFT_CASE(TstOldDesktop, aRealOldSystem)
UPDRAFT_CASE(TstOldDesktop, codecsAndUnknownComputers)
UPDRAFT_CASE(TstOldDesktop, theRelaysDoorForOldClients)
