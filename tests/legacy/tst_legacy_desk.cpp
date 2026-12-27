// The old clients' side of a desktop session, without a network: its key, the tiles, the messages, the limits, and what the link sends again.
#include "PretendScreen.h"
#include "updraft/base/Crypto.h"
#include "updraft/desk/RunTiles.h"
#include "updraft/desk/Wire.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Desk.h"
#include "updraft/legacy/DeskLink.h"
#include "updraft/legacy/DeskSession.h"
#include "updraft/legacy/Paths.h"
#include "updraft/legacy/WholeClicks.h"
#include "updraft/live/Parcel.h"

#include "Test.h"
#include "TestFleet.h"
#include "Utility.h"

#include <set>
#include <variant>

using namespace updraft;
using base::Json;
using desk::InputEvent;
using desk::Wire;
using legacy::Desk;
using legacy::DeskLink;
using legacy::DeskSession;
using legacy::Screen;
using legacy::ScreenTiles;
using sealed::Handshake;
using test::PretendScreen;
using M = desk::Messages;

class TstLegacyDesk
{
    // A session with a viewer that reads the records at once.
    struct Bench
    {
        PretendScreen screen;
        DeskSession::Options options;
        sealed::SecureChannel viewer;
        std::unique_ptr<DeskSession> s;
        desk::RunTilesDecoder decoder;
        desk::ImagePtr picture;
        std::vector<Wire::Any> said;
        std::string data, bytes; // the messages point into what they came in
        bool acks = true;
        std::size_t waiting = 0;

        explicit Bench(bool control = true, Screen::Layout layout = Screen::Layout::Bits8)
            : screen(200, 130, layout)
        {
            screen.manual = true;
            options.control = control;
            auto a = Handshake::KeyPair::make(), b = Handshake::KeyPair::make();
            auto host = Handshake::host(a, b.publicKey, "t");
            viewer = std::move(Handshake::viewer(b, a.publicKey, "t")->channel);
            s = std::make_unique<DeskSession>(screen, options, std::move(host->channel), screen.time,
                                              DeskSession::Line
                                              {
                                                  [this](std::string r)
                                                  {
                                                      heard(r);
                                                  },
                                                  [this]
                                                  {
                                                      return waiting;
                                                  }
                                              });
        }

        void heard(const std::string& record)
        {
            bytes = *viewer.open(record);
            const auto m = Wire::decode(bytes);
            REQUIRE(m);

            if (const auto* v = std::get_if<M::Video>(&*m))
            {
                return video(*v);
            }

            said.push_back(*m);
        }

        void video(const M::Video& v)
        {
            std::string err;
            data.append(v.data);

            if (data.size() < v.total)
            {
                return;
            }

            picture = decoder.decode({ v.codec, v.key, v.width, v.height, std::exchange(data, {}) }, &err);
            REQUIRE_MESSAGE(picture, err);
            m_frames.push_back(v.frame);
        }

        void say(const Wire::Any& m) { s->received(viewer.seal(Wire::encode(m)), screen.time); }

        void ready()
        {
            say(M::Ready
            {
                { desk::Codec::H264, desk::Codec::Tiles, desk::Codec::RunTiles },
                30
            });
        }

        void round(std::uint64_t later = 50)
        {
            screen.time += later;
            s->tick(screen.time);
            s->draw(screen.time);
            acknowledge();
        }

        void acknowledge()
        {
            for (const std::uint32_t f : std::exchange(m_frames, {}))
            {
                if (acks)
                {
                    say(M::Ack
                    {
                        f
                    });
                }
            }
        }

        std::uint32_t pixel(int x, int y) const
        {
            const auto* p = picture->pixels() + y * picture->stride() + x * 4;
            return std::uint32_t(p[2]) << 16 | std::uint32_t(p[1]) << 8 | p[0];
        }

        template <class T>
        int count() const
        {
            return int(std::count_if(said.begin(), said.end(),
                                     [](const Wire::Any& m)
                                     {
                                         return std::holds_alternative<T>(m);
                                     }));
        }

        std::string bye() const
        {
            return said.empty() || !std::holds_alternative<M::Bye>(said.back()) ? ""
                                                                                : std::get<M::Bye>(said.back()).reason;
        }

    private:
        std::vector<std::uint32_t> m_frames;
    };

public:
    void everySessionHasItsOwnKey()
    {
        const auto keys = base::Crypto::generateKeyPair(), others = base::Crypto::generateKeyPair();

        const std::string viewer(32, 'v'), session(32, 'a');
        const Desk::Seed seed
        {
            keys.secretKey,
            session,
            "kim",
            viewer,
            7,
            100
        };

        std::vector<Desk::Seed> all(8, seed);
        const std::string other(32, 'w'), later(32, 'b');
        all[1].secret = others.secretKey;
        all[2].session = later;
        all[3].account = "ki";
        all[4].viewerKey = other;
        all[5].serial = 8;
        all[6].counter = 101;
        all[7].serial = 71; // not the same as a serial of 7 and a counter that begins with 1
        all[7].counter = 0;

        std::set<std::string> secrets;
        for (const auto& s : all)
        {
            const auto k = Desk::keysFor(s);
            UPDRAFT_COMPARE(k.publicKey.size(), std::size_t(32));
            UPDRAFT_COMPARE(k.publicKey, Desk::keysFor(s).publicKey);
            REQUIRE(secrets.insert(k.secretKey).second);
        }

        // and it is a key pair: both ends come to the same
        const auto mine = Desk::keysFor(seed), theirs = Handshake::KeyPair::make();
        UPDRAFT_COMPARE(Handshake::host(mine, theirs.publicKey, "t")->code,
                        Handshake::viewer(theirs, mine.publicKey, "t")->code);
        REQUIRE(Handshake::KeyPair::of("short").publicKey.empty());
    }

    void showsTheScreenInEveryDepth()
    {
        using L = Screen::Layout;

        for (const L l : { L::Bits1, L::Bits2, L::Bits4, L::Bits8, L::Rgb555Big, L::Xrgb32, L::Bgr24 })
        {
            Bench b(false, l);
            b.ready();

            for (int i = 0; i < 6; ++i)
            {
                b.round();
            }

            const auto w = std::get<M::Welcome>(b.said.front());
            UPDRAFT_COMPARE(w.displays.at(0).width, 200);
            UPDRAFT_COMPARE(w.backend, std::string("pretend"));
            REQUIRE((!w.macros && w.scope == desk::Scope::View));
            const auto shape = b.screen.shape();
            int stride = 0;
            const std::uint8_t* rows = b.screen.rows(129, 1, &stride);
            const auto want = [&](int x) -> std::uint32_t
            {
                const auto five = [](std::uint32_t v)
                {
                    return (v & 31) << 3 | (v & 31) >> 2;
                };

                const std::uint32_t word = std::uint32_t(rows[2 * x]) << 8 | rows[2 * x + 1];
                switch (l)
                {
                case L::Bits1:
                    return shape.palette[rows[x / 8] >> (7 - x % 8) & 1];
                case L::Bits2:
                    return shape.palette[rows[x / 4] >> (6 - x % 4 * 2) & 3];
                case L::Bits4:
                    return shape.palette[rows[x / 2] >> (4 - x % 2 * 4) & 15];
                case L::Bits8:
                    return shape.palette[rows[x]];
                case L::Rgb555Big:
                    return five(word >> 10) << 16 | five(word >> 5) << 8 | five(word);
                case L::Xrgb32:
                    return std::uint32_t(rows[4 * x + 1]) << 16 | std::uint32_t(rows[4 * x + 2]) << 8 | rows[4 * x + 3];
                case L::Bgr24:
                    return std::uint32_t(rows[3 * x + 2]) << 16 | std::uint32_t(rows[3 * x + 1]) << 8 | rows[3 * x];
                }

                return 0;
            };

            for (const int x : { 0, 1, 7, 63, 64, 130, 199 })
            {
                REQUIRE_MESSAGE(b.pixel(x, 129) == want(x), "layout " << int(l) << " x " << x);
            }
        }
    }

    void sendsWhatChangedAndNothingElse()
    {
        Bench b;
        b.ready();

        for (int i = 0; i < 6; ++i)
        {
            b.round();
        }

        UPDRAFT_COMPARE(b.pixel(199, 129), b.screen.pixel(199, 129));
        const desk::ImagePtr before = b.picture;
        b.round();
        REQUIRE(b.picture == before);
        b.screen.set(70, 70, 99);
        b.round();
        REQUIRE(b.picture != before);
        UPDRAFT_COMPARE(b.pixel(70, 70), b.screen.pixel(70, 70));
        // Other colours for the same numbers: everything again.
        std::vector<std::uint32_t> palette(256, 0x445566);
        b.screen.colours(palette);

        for (int i = 0; i < 6; ++i)
        {
            b.round();
        }

        UPDRAFT_COMPARE(b.pixel(3, 3), 0x445566u);
        UPDRAFT_COMPARE(b.count<M::Welcome>(), 2);
        // A viewer that lost its place asks for all of it.
        b.decoder = {};
        b.say(M::NeedKey{});

        for (int i = 0; i < 6; ++i)
        {
            b.round();
        }

        UPDRAFT_COMPARE(b.pixel(199, 129), 0x445566u);
    }

    void waitsForTheViewerAndForTheProcessor()
    {
        Bench b;
        b.acks = false;
        b.ready();

        for (int i = 0; i < 10; ++i)
        {
            b.screen.set(0, 0, std::uint8_t(i));
            b.round();
        }

        const int reads = b.screen.reads;
        b.round();
        UPDRAFT_COMPARE(b.screen.reads, reads); // three pictures are on their way: no more until the viewer has them
        // A computer that needs half a second for a row of tiles has input in between.
        Bench slow;
        slow.screen.readTakes = 500;
        slow.ready();
        slow.round();
        UPDRAFT_COMPARE(slow.screen.reads, 1);
        slow.round(500);
        UPDRAFT_COMPARE(slow.screen.reads, 2);

        for (int i = 0; i < 6; ++i)
        {
            slow.round(500);
        }

        UPDRAFT_COMPARE(slow.pixel(199, 129), slow.screen.pixel(199, 129));
        // One that encrypts slowly sends less at a time: a tile at least, and in the end all of it.
        Bench little;
        little.ready();
        little.s->draw(little.screen.time += 50, DeskSession::kReading, 1);
        const int first = little.screen.reads;

        for (int i = 0; i < 40; ++i)
        {
            little.screen.time += 50;
            little.s->draw(little.screen.time, DeskSession::kReading, 1);
            little.acknowledge();
        }

        REQUIRE(first == 1);
        UPDRAFT_COMPARE(little.pixel(199, 129), little.screen.pixel(199, 129));
        // Pings nobody reads the answers of.
        slow.waiting = 1 << 20;

        for (int i = 0; i < 50; ++i)
        {
            slow.say(M::Ping
            {
                1
            });
        }

        UPDRAFT_COMPARE(slow.count<M::Pong>(), 0);
    }

    void onlyWhoMayControlDoes()
    {
        Bench b(false);
        b.ready();
        b.say(InputEvent::key(4, true));
        b.say(InputEvent::press(fleet::MouseButton::Left, true));
        REQUIRE(b.screen.inputs().empty());
        UPDRAFT_COMPARE(b.count<M::Notice>(), 1); // once is enough
        Bench c;
        c.ready();
        c.say(InputEvent::key(4, true));
        c.say(InputEvent::type("grüß"));
        c.say(InputEvent::scroll(0, 1));
        c.say(M::PlayMacro
        {
            "{}"
        });
        UPDRAFT_COMPARE(c.screen.inputs().size(), std::size_t(2));
        UPDRAFT_COMPARE(c.count<M::Notice>(), 2); // no wheel here, and no macros
        UPDRAFT_COMPARE(c.count<M::Held>(), 1);   // the person's own mouse goes on working, and that is said once
        c.say(M::Hold
        {
            true
        });
        UPDRAFT_COMPARE(c.count<M::Held>(), 2);
        REQUIRE((std::all_of(c.said.begin(), c.said.end(),
                             [](const auto& m)
                             {
                                 const auto* h = std::get_if<M::Held>(&m);
                                 return !h || h->state == desk::LocalInput::Cannot;
                             }) &&
                 b.count<M::Held>() == 0));
        const auto n = c.s->counts(c.screen.time);
        REQUIRE((n.keys == 1 && n.characters == 4 && n.clicks == 0));
        c.screen.noControl = "control-unsupported";
        c.say(InputEvent::key(5, true));
        UPDRAFT_COMPARE(c.screen.inputs().size(), std::size_t(2));
    }

    // However it ends, nothing stays pressed.
    void everyEndLetsGo()
    {
        const auto held = [](Bench& b)
        {
            b.ready();
            b.say(InputEvent::key(4, true));
            b.say(InputEvent::press(fleet::MouseButton::Left, true));
            REQUIRE(!b.screen.holdsNothing());
        };

        const std::pair<const char*, std::function<void(Bench&)>> ends[] =
        {
            {
                "ended-by-viewer",
                [](Bench& b)
                {
                    b.say(M::Bye
                    {
                        "done"
                    });
                }
            },
            {
                "ended-here",
                [](Bench& b)
                {
                    b.screen.endUsed = true;
                    b.round();
                }
            },
            {
                "locked",
                [](Bench& b)
                {
                    b.screen.trouble = "locked";
                    b.round(500);
                }
            },
            {
                "capture",
                [](Bench& b)
                {
                    b.screen.trouble =
                        "view-unsupported";
                    b.round(500);
                }
            },
            {
                "timeout",
                [](Bench& b)
                {
                    b.round(12001);
                }
            },
            {
                "expired",
                [](Bench& b)
                {
                    for (int i = 0; i < 361; ++i)
                    {
                        b.round(10000);

                        if (!b.s->over())
                        {
                            b.say(M::Ping
                            {
                                1
                            });
                        }
                    }
                }
            },
            {
                "tampered",
                [](Bench& b)
                {
                    b.s->received("nonsense",
                                  b.screen.time);
                }
            },
            {
                "protocol",
                [](Bench& b)
                {
                    b.ready();
                }
            },
            {
                "protocol",
                [](Bench& b)
                {
                    b.say(M::Pong
                    {
                        1
                    });
                }
            },
            {
                "capture",
                [](Bench& b)
                {
                b.screen.unreadable = true;
                b.round();
                }
            }
        };

        for (const auto& [reason, end] : ends)
        {
            Bench b;
            held(b);
            end(b);
            UPDRAFT_COMPARE(b.s->reason(), std::string(reason));
            REQUIRE_MESSAGE(b.screen.holdsNothing(), reason);
            const std::size_t inputs = b.screen.inputs().size();
            b.say(InputEvent::key(4, true));
            UPDRAFT_COMPARE(b.screen.inputs().size(), inputs); // it is over
            b.s->finish(b.screen.time);
            UPDRAFT_COMPARE(b.bye(), std::string(reason));
        }

        Bench quiet;
        held(quiet);
        quiet.round(4001);
        REQUIRE((quiet.screen.holdsNothing() && !quiet.s->over())); // let go, but not over
        Bench gone;
        held(gone);
        gone.s.reset();
        REQUIRE(gone.screen.holdsNothing());
    }

    void beforeAViewerIsThere()
    {
        Bench b;
        b.say(M::Ping
        {
            1
        });
        UPDRAFT_COMPARE(b.s->reason(), std::string("protocol"));
        Bench old; // a console that does not know these pictures
        old.say(M::Ready
        {
            { desk::Codec::H264, desk::Codec::Tiles },
            60
        });
        UPDRAFT_COMPARE(old.s->reason(), std::string("unsupported"));
        Bench nobody;
        nobody.round(119000);
        REQUIRE((!nobody.s->over() && nobody.said.empty() && nobody.screen.reads == 0)); // nothing is looked at
        nobody.round(1001);
        UPDRAFT_COMPARE(nobody.s->reason(), std::string("no-viewer"));
        nobody.s->finish(nobody.screen.time);
        REQUIRE(nobody.said.empty());
    }

    // Requests and answers get lost; every message arrives once and in order.
    void theLinkSendsAgain()
    {
        using live::Parcel;
        test::Random rng(0x117);
        std::vector<std::string> arrived, sent, got, theirs;
        std::uint64_t taken = 0;
        DeskLink link(
            [&](const Json& body, int* status, Json* answer) -> std::string
            {
                if (rng.bounded(4u) == 0)
                {
                    return "lost on the way there";
                }

                const auto p = Parcel::parse(body["parcel"].asString());
                REQUIRE((p && p->carries && p->from <= taken && p->ack <= theirs.size() &&
                         body["link"].asString() == "l" && body["ticket"].asString() == "t"));

                for (std::size_t i = std::size_t(taken - p->from); i < p->messages.size() && rng.bounded(5u);
                     ++i, ++taken)
                {
                    arrived.push_back(p->messages[i]);
                }

                if (rng.bounded(4u) == 0)
                {
                    return "lost on the way back";
                }

                Parcel back;
                back.ack = taken;
                back.from = p->ack;
                back.carries = true;
                back.messages.assign(theirs.begin() + std::ptrdiff_t(p->ack), theirs.end());
                *status = rng.bounded(6u) ? 200 : 502;
                *answer = Json().set("parcel", back.dump());
                return {};
            },
            "l", "t");

        for (int i = 0; i < 400; ++i)
        {
            if (i < 300)
            {
                sent.push_back("m" + std::to_string(i));
                link.send(sent.back());
                theirs.push_back("t" + std::to_string(i));
            }

            link.turn(0, &got);
        }

        REQUIRE((arrived == sent && got == theirs));
        UPDRAFT_COMPARE(link.waiting(), std::size_t(0));

        for (const int status : { 400, 401, 403, 404, 406, 409 })
        {
            DeskLink no(
                [status](const Json&, int* s, Json*)
                {
                    *s = status;
                    return std::string();
                },
                "l", "t");
            REQUIRE(no.turn(0, &got) == DeskLink::Turn::Over);
        }
    }

    // Whoever is slow says less at once, so that the other side hears of it in time.
    void theLinkGoesByTheComputersSpeed()
    {
        std::size_t messages = 0;
        DeskLink link(
            [&](const Json& body, int* status, Json* answer) -> std::string
            {
                const auto p = live::Parcel::parse(body["parcel"].asString());
                messages = p->messages.size();
                live::Parcel back;
                back.ack = p->from + messages;
                back.carries = true;
                *status = 200;
                *answer = Json().set("parcel", back.dump());
                return {};
            },
            "l", "t");
        std::vector<std::string> got;
        const auto after = [&](std::uint64_t milliseconds, int times)
        {
            for (int i = 0; i < times; ++i)
            {
                link.took(milliseconds);
            }

            for (int i = 0; i < 200; ++i)
            {
                link.send(std::string(1024, 'x'));
            }

            REQUIRE(link.turn(0, &got) == DeskLink::Turn::Fine);
            return messages;
        };

        UPDRAFT_COMPARE(after(2000, 5), std::size_t(8)); // neither slow nor quick: as it began
        UPDRAFT_COMPARE(after(50, 9), std::size_t(128));
        UPDRAFT_COMPARE(after(5000, 2), std::size_t(32));
        UPDRAFT_COMPARE(after(5000, 9), std::size_t(4));
        link.send(std::string(200 * 1024, 'x')); // and one that is larger goes all the same

        for (int i = 0; i < 600 && link.waiting() > 0; ++i)
        {
            link.turn(0, &got);
        }

        UPDRAFT_COMPARE(link.waiting(), std::size_t(0));
    }

    // Where one program at a time runs, a press waits for its release.
    void aPressWaitsForItsRelease()
    {
        legacy::WholeClicks w;
        const auto left = fleet::MouseButton::Left, right = fleet::MouseButton::Right;
        UPDRAFT_COMPARE(w.take(InputEvent::move(0, 0.1, 0.1)).size(), std::size_t(1));
        REQUIRE(w.take(InputEvent::press(left, true)).empty());

        for (int i = 0; i < 1000; ++i)
        {
            REQUIRE(w.take(InputEvent::move(0, i / 1000.0, 0)).empty());
        }

        REQUIRE((w.take(InputEvent::press(right, true)).empty() && w.take(InputEvent::press(right, false)).empty() &&
                 w.waiting()));
        const auto all = w.take(InputEvent::press(left, false));
        UPDRAFT_COMPARE(all.size(), legacy::WholeClicks::kMost + 3);
        REQUIRE((all.front().down && !all.back().down && all.back().button == left && !w.waiting()));
        UPDRAFT_COMPARE(all.at(legacy::WholeClicks::kMost - 1).x, 0.999);
        UPDRAFT_COMPARE(w.take(InputEvent::key(4, true)).size(), std::size_t(1));
    }

    void settings()
    {
        test::TestFleet fleet(base::Time::now());
        const legacy::Paths paths(legacy::Paths::Style::Posix);
        const auto read = [&](const char* desktop, std::string* why)
        {
            const Json o = Json()
                               .set("root_certificate", base::Crypto::toBase64(fleet.root.front().der()))
                               .set("source", Json().set("url", "http://10.0.0.1/updates"))
                               .set("desktop", *Json::parse(desktop));
            return legacy::Config::fromJson(o.dump(), paths, why);
        };

        std::string why;
        auto c = read("{}", &why);
        REQUIRE_MESSAGE(c, why);
        REQUIRE((!c->desktop.enabled && !c->desktop.control && c->desktop.ask && c->desktop.maxMinutes == 60));
        c = read(R"({"enabled":true,"control":true,"ask":false,"max_minutes":5,"max_fps":4})", &why);
        REQUIRE((c && c->desktop.enabled && c->desktop.control && !c->desktop.ask && c->desktop.maxMinutes == 5 &&
                 c->desktop.maxFps == 4));

        for (const char* bad :
        {
            R"({"enabled":1})", R"({"max_minutes":0})", R"({"max_minutes":6000000})", R"({"max_fps":61})",
            R"({"macros":true})", "[]"
        })
        {
            REQUIRE_MESSAGE(!read(bad, &why), bad);
        }
    }
};

UPDRAFT_CASE(TstLegacyDesk, everySessionHasItsOwnKey)
UPDRAFT_CASE(TstLegacyDesk, showsTheScreenInEveryDepth)
UPDRAFT_CASE(TstLegacyDesk, sendsWhatChangedAndNothingElse)
UPDRAFT_CASE(TstLegacyDesk, waitsForTheViewerAndForTheProcessor)
UPDRAFT_CASE(TstLegacyDesk, onlyWhoMayControlDoes)
UPDRAFT_CASE(TstLegacyDesk, everyEndLetsGo)
UPDRAFT_CASE(TstLegacyDesk, beforeAViewerIsThere)
UPDRAFT_CASE(TstLegacyDesk, theLinkSendsAgain)
UPDRAFT_CASE(TstLegacyDesk, theLinkGoesByTheComputersSpeed)
UPDRAFT_CASE(TstLegacyDesk, aPressWaitsForItsRelease)
UPDRAFT_CASE(TstLegacyDesk, settings)
