// The old clients' side of a desktop session, without a network: its key, the tiles, the messages, the limits, and what
// the link sends again.
#include "FakeMachine.h"
#include "PretendScreen.h"
#include "support/Random.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/desk/Messages.h"
#include "updraft/desk/RunTiles.h"
#include "updraft/desk/RunTilesDecoder.h"
#include "updraft/desk/Wire.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Desk.h"
#include "updraft/legacy/DeskLink.h"
#include "updraft/legacy/DeskSession.h"
#include "updraft/legacy/DeskWire.h"
#include "updraft/legacy/Paths.h"
#include "updraft/legacy/WholeClicks.h"
#include "updraft/live/Parcel.h"
#include "updraft/model/LineProof.h"

#include <algorithm>
#include <set>
#include <variant>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

using namespace updraft;
using base::Json;
using desk::InputEvent;
using desk::Wire;
using legacy::Desk;
using legacy::DeskLink;
using legacy::DeskSession;
using legacy::Screen;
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
        // the messages point into what they came in
        std::string data;
        std::string bytes;
        bool acks = true;
        std::size_t waiting = 0;

        explicit Bench(bool control = true, Screen::Layout layout = Screen::Layout::Bits8)
            : screen(200, 130, layout)
        {
            screen.manual = true;
            options.control = control;
            start();
        }

        void start()
        {
            auto pair = Handshake::KeyPair::make();
            auto otherPair = Handshake::KeyPair::make();
            auto host = Handshake::host(pair, otherPair.publicKey, "t");

            viewer = std::move(Handshake::viewer(otherPair, pair.publicKey, "t")->channel);

            const auto onRecord = [this](std::string r)
            {
                heard(r);
            };

            const auto isWaiting = [this]
            {
                return waiting;
            };

            s = std::make_unique<DeskSession>(screen, options, std::move(host->channel), screen.time,
                                              DeskSession::Line
                                              {
                                                  onRecord,
                                                  isWaiting
                                              });
        }

        void heard(const std::string& record)
        {
            bytes = *viewer.open(record);

            const auto wire = Wire::decode(bytes);

            REQUIRE(wire);

            if (const auto* currentVideo = std::get_if<M::Video>(&*wire))
            {
                return video(*currentVideo);
            }

            said.push_back(*wire);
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

        void takes() // a viewer that wants to do something
        {
            ready();
            say(M::Control
            {
                true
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
            const auto matches = [](const Wire::Any& m)
            {
                return std::holds_alternative<T>(m);
            };

            return int(std::ranges::count_if(said, matches));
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
        const auto keys = base::Crypto::generateKeyPair();
        const auto others = base::Crypto::generateKeyPair();

        const std::string viewer(32, 'v');
        const std::string session(32, 'a');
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
        const std::string other(32, 'w');
        const std::string later(32, 'b');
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
            const auto otherKeys = Desk::keysFor(s);

            UPDRAFT_COMPARE(otherKeys.publicKey.size(), std::size_t(32));
            UPDRAFT_COMPARE(otherKeys.publicKey, Desk::keysFor(s).publicKey);
            REQUIRE(secrets.insert(otherKeys.secretKey).second);
        }

        // and it is a key pair: both ends come to the same
        const auto mine = Desk::keysFor(seed);
        const auto theirs = Handshake::KeyPair::make();

        UPDRAFT_COMPARE(Handshake::host(mine, theirs.publicKey, "t")->code,
                        Handshake::viewer(theirs, mine.publicKey, "t")->code);
        REQUIRE(Handshake::KeyPair::of("short").publicKey.empty());
    }

    void showsTheScreenInEveryDepth()
    {
        using L = Screen::Layout;

        for (const L l : { L::Bits1, L::Bits2, L::Bits4, L::Bits8, L::Rgb555Big, L::Xrgb32, L::Bgr24 })
        {
            Bench bench(false, l);

            bench.ready();

            for (int i = 0; i < 6; ++i)
            {
                bench.round();
            }

            const auto welcome = std::get<M::Welcome>(bench.said.front());

            UPDRAFT_COMPARE(welcome.displays.at(0).width, 200);
            REQUIRE(bench.count<M::SoundOffer>() == 1); // at once, so that the console switches its buttons off
            bench.say(M::SoundWish
            {
                desk::SoundLine::Room,
                true,
                {}
            });
            REQUIRE((bench.count<M::SoundState>() == 1 && !bench.s->over()));
            UPDRAFT_COMPARE(welcome.backend, std::string("pretend"));
            REQUIRE((!welcome.macros && welcome.scope == desk::Scope::View));

            const auto shape = bench.screen.shape();
            int stride = 0;
            const std::uint8_t* rows = bench.screen.rows(129, 1, &stride);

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
                REQUIRE_MESSAGE(bench.pixel(x, 129) == want(x), "layout " << int(l) << " x " << x);
            }
        }
    }

    void sendsWhatChangedAndNothingElse()
    {
        Bench bench;

        bench.ready();

        for (int i = 0; i < 6; ++i)
        {
            bench.round();
        }

        UPDRAFT_COMPARE(bench.pixel(199, 129), bench.screen.pixel(199, 129));

        const desk::ImagePtr before = bench.picture;

        bench.round();
        REQUIRE(bench.picture == before);
        bench.screen.set(70, 70, 99);
        bench.round();
        REQUIRE(bench.picture != before);
        UPDRAFT_COMPARE(bench.pixel(70, 70), bench.screen.pixel(70, 70));

        // Other colours for the same numbers: everything again.
        std::vector<std::uint32_t> palette(256, 0x445566);

        bench.screen.colours(palette);

        for (int i = 0; i < 6; ++i)
        {
            bench.round();
        }

        UPDRAFT_COMPARE(bench.pixel(3, 3), 0x445566u);
        UPDRAFT_COMPARE(bench.count<M::Welcome>(), 2);

        // A viewer that lost its place asks for all of it.
        bench.decoder = {};
        bench.say(M::NeedKey{});

        for (int i = 0; i < 6; ++i)
        {
            bench.round();
        }

        UPDRAFT_COMPARE(bench.pixel(199, 129), 0x445566u);
    }

    void waitsForTheViewerAndForTheProcessor()
    {
        Bench bench;
        bench.acks = false;

        bench.ready();

        for (int i = 0; i < 10; ++i)
        {
            bench.screen.set(0, 0, std::uint8_t(i));
            bench.round();
        }

        const int reads = bench.screen.reads;

        bench.round();
        UPDRAFT_COMPARE(bench.screen.reads,
                        reads); // three pictures are on their way: no more until the viewer has them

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
        Bench bench(false);

        bench.ready();
        bench.say(InputEvent::key(4, true));
        bench.say(InputEvent::press(fleet::MouseButton::Left, true));
        REQUIRE(bench.screen.inputs().empty());
        UPDRAFT_COMPARE(bench.count<M::Notice>(), 1); // once is enough

        bench.say(M::Control
        {
            true
        });
        bench.say(InputEvent::key(4, true));
        REQUIRE((bench.screen.inputs().empty() && !bench.s->controls()));
        REQUIRE(!std::get<M::Controlled>(bench.said.back()).on);

        Bench currentBench;

        currentBench.takes();
        currentBench.say(InputEvent::key(4, true));
        currentBench.say(InputEvent::type("grüß"));
        currentBench.say(InputEvent::scroll(0, 1));
        currentBench.say(M::PlayMacro
        {
            "{}"
        });
        UPDRAFT_COMPARE(currentBench.screen.inputs().size(), std::size_t(2));
        UPDRAFT_COMPARE(currentBench.count<M::Notice>(), 2); // no wheel here, and no macros
        UPDRAFT_COMPARE(currentBench.count<M::Held>(),
                        1); // the person's own mouse goes on working, and that is said once
        currentBench.say(M::Hold
        {
            true
        });
        UPDRAFT_COMPARE(currentBench.count<M::Held>(), 2);

        const auto matches = [](const auto& m)
        {
            const auto* held = std::get_if<M::Held>(&m);

            return !held || held->state == desk::LocalInput::Cannot;
        };

        REQUIRE((std::ranges::all_of(currentBench.said, matches) && bench.count<M::Held>() == 0));

        const auto counts = currentBench.s->counts(currentBench.screen.time);

        REQUIRE((counts.keys == 1 && counts.characters == 4 && counts.clicks == 0));
        currentBench.screen.noControl = "control-unsupported";
        currentBench.say(InputEvent::key(5, true));
        UPDRAFT_COMPARE(currentBench.screen.inputs().size(), std::size_t(2));
    }

    // As often as they like, and only in between something is done here.
    void controlIsTakenAndGivenBack()
    {
        Bench bench;

        bench.ready();
        bench.say(InputEvent::key(4, true));
        REQUIRE((bench.screen.inputs().empty() && bench.count<M::Notice>() == 1 && bench.count<M::Held>() == 0));

        for (const std::size_t turn : { 0u, 1u })
        {
            bench.say(M::Control
            {
                true
            });
            REQUIRE((bench.s->controls() && bench.count<M::Held>() == 1));
            bench.say(InputEvent::key(4, true));
            bench.say(InputEvent::press(fleet::MouseButton::Left, true));
            REQUIRE(!bench.screen.holdsNothing());
            bench.round(3000);
            bench.say(M::Control
            {
                false
            });
            REQUIRE((!bench.s->controls() && bench.screen.holdsNothing() && !bench.s->over()));
            bench.say(InputEvent::key(5, true));
            UPDRAFT_COMPARE(bench.screen.inputs().size(), 4 * (turn + 1));
            bench.round(3000);
        }

        UPDRAFT_COMPARE(bench.count<M::Controlled>(), 4);
        UPDRAFT_COMPARE(bench.s->counts(bench.screen.time).controlled, std::int64_t(6));

        Bench narrowed(false);

        narrowed.options.whyNotControl = "only-see";

        narrowed.start();
        narrowed.ready();
        narrowed.round();
        UPDRAFT_COMPARE(std::get<M::Welcome>(narrowed.said.front()).whyNot, std::string("only-see"));
    }

    // However it ends, nothing stays pressed.
    void everyEndLetsGo()
    {
        const auto held = [](Bench& b)
        {
            b.takes();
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
            Bench bench;

            held(bench);
            end(bench);
            UPDRAFT_COMPARE(bench.s->reason(), std::string(reason));
            REQUIRE_MESSAGE(bench.screen.holdsNothing(), reason);

            const std::size_t inputs = bench.screen.inputs().size();

            bench.say(InputEvent::key(4, true));
            UPDRAFT_COMPARE(bench.screen.inputs().size(), inputs); // it is over
            bench.s->finish(bench.screen.time);
            UPDRAFT_COMPARE(bench.bye(), std::string(reason));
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
        Bench bench;

        bench.say(M::Ping
        {
            1
        });
        UPDRAFT_COMPARE(bench.s->reason(), std::string("protocol"));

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
        std::vector<std::string> arrived;
        std::vector<std::string> sent;
        std::vector<std::string> got;
        std::vector<std::string> theirs;
        std::uint64_t taken = 0;

        const auto post = [&](const Json& body, int* status, Json* answer) -> std::string
        {
            if (rng.bounded(4u) == 0)
            {
                return "lost on the way there";
            }

            const auto parcel = Parcel::parse(body["parcel"].asString());

            REQUIRE((parcel && parcel->carries && parcel->from <= taken && parcel->ack <= theirs.size() &&
                     body["link"].asString() == "l" && body["ticket"].asString() == "t"));

            for (std::size_t i = std::size_t(taken - parcel->from); i < parcel->messages.size() && rng.bounded(5u);
                 ++i, ++taken)
            {
                arrived.push_back(parcel->messages[i]);
            }

            if (rng.bounded(4u) == 0)
            {
                return "lost on the way back";
            }

            Parcel back;
            back.ack = taken;
            back.from = parcel->ack;
            back.carries = true;

            back.messages.assign(theirs.begin() + std::ptrdiff_t(parcel->ack), theirs.end());

            *status = rng.bounded(6u) ? 200 : 502;
            *answer = Json().set("parcel", back.dump());

            return {};
        };

        DeskLink link(post, "l", "t");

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
            auto answerStatus = [status](const Json&, int* s, Json*)
            {
                *s = status;

                return std::string();
            };

            DeskLink no(std::move(answerStatus), "l", "t");

            REQUIRE(no.turn(0, &got) == DeskLink::Turn::Over);
        }
    }

    // A server that takes what it is sent, and says what the test lets it say.
    struct Quiet : legacy::Stream
    {
        std::string& says;

        explicit Quiet(std::string& text)
            : says(text)
        {}

        std::ptrdiff_t read(char* to, std::size_t most) override
        {
            const std::size_t n = std::min(most, says.size());

            says.copy(to, n);
            says.erase(0, n);
            return std::ptrdiff_t(n);
        }

        bool write(const char*, std::size_t) override { return true; }

        bool finish() override { return true; }

        Ready ready() override { return says.empty() ? Ready::No : Ready::Yes; }
    };

    // The server takes signed requests only in their order, so none goes while the one that asks for a line has no
    // answer; but nobody waits for that longer than some seconds.
    void nothingOvertakesTheLinesRequest()
    {
        for (const std::string answer :
             { "HTTP/1.1 101 Fine\r\nX-Updraft-Link: l\r\n\r\n", "HTTP/1.1 401 No\r\n\r\n", "" })
        {
            test::FakeMachine machine;
            std::string says;
            std::int64_t clock = 100;
            int posts = 0;
            std::string why;

            machine.onConnect = [&](const std::string&, int, std::string*)
            {
                return std::make_unique<Quiet>(says);
            };

            const auto place = legacy::Address::parse("http://fleet.example.com/v1/old", machine.paths(), &why);

            REQUIRE_MESSAGE(place, why);

            DeskLink::Standing standing;

            standing.open = [&]
            {
                return legacy::DeskWire::open(machine, *place, "sealed", "l",
                                              LineProof("shared", "sealed", LineProof::End::Machine), &why);
            };

            standing.seconds = [&]
            {
                return clock;
            };

            const auto post = [&](const Json&, int* status, Json* back) -> std::string
            {
                live::Parcel parcel;
                parcel.carries = true;

                ++posts;

                *status = 200;
                *back = Json().set("parcel", parcel.dump());

                return {};
            };

            DeskLink link(post, "l", "t", std::move(standing));
            std::vector<std::string> got;

            for (int i = 0; i < 5; ++i)
            {
                REQUIRE(link.turn(0, &got) == DeskLink::Turn::Fine);
                REQUIRE((link.stays() && posts == 0));
            }

            says = answer;
            clock += answer.empty() ? 5 : 0;
            REQUIRE(link.turn(0, &got) == DeskLink::Turn::Fine);
            UPDRAFT_COMPARE(posts, 1);
        }
    }

    // Whoever is slow says less at once, so that the other side hears of it in time.
    void theLinkGoesByTheComputersSpeed()
    {
        std::size_t messages = 0;

        const auto post = [&](const Json& body, int* status, Json* answer) -> std::string
        {
            const auto parcel = live::Parcel::parse(body["parcel"].asString());

            messages = parcel->messages.size();

            live::Parcel back;
            back.ack = parcel->from + messages;
            back.carries = true;
            *status = 200;
            *answer = Json().set("parcel", back.dump());

            return {};
        };

        DeskLink link(post, "l", "t");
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
        legacy::WholeClicks clicks;
        const auto left = fleet::MouseButton::Left;
        const auto right = fleet::MouseButton::Right;

        UPDRAFT_COMPARE(clicks.take(InputEvent::move(0, 0.1, 0.1)).size(), std::size_t(1));
        REQUIRE(clicks.take(InputEvent::press(left, true)).empty());

        for (int i = 0; i < 1000; ++i)
        {
            REQUIRE(clicks.take(InputEvent::move(0, i / 1000.0, 0)).empty());
        }

        REQUIRE((clicks.take(InputEvent::press(right, true)).empty() &&
                 clicks.take(InputEvent::press(right, false)).empty() && clicks.waiting()));

        const auto all = clicks.take(InputEvent::press(left, false));

        UPDRAFT_COMPARE(all.size(), legacy::WholeClicks::kMost + 3);
        REQUIRE((all.front().down && !all.back().down && all.back().button == left && !clicks.waiting()));
        UPDRAFT_COMPARE(all.at(legacy::WholeClicks::kMost - 1).x, 0.999);
        UPDRAFT_COMPARE(clicks.take(InputEvent::key(4, true)).size(), std::size_t(1));
    }

    void settings()
    {
        test::TestFleet fleet(base::Time::now());
        const legacy::Paths paths(legacy::Paths::Style::Posix);

        const auto read = [&](const char* desktop, std::string* why)
        {
            const Json json = Json()
                                  .set("root_certificate", base::Crypto::toBase64(fleet.root.front().der()))
                                  .set("source", Json().set("url", "http://10.0.0.1/updates"))
                                  .set("desktop", *Json::parse(desktop));

            return legacy::Config::fromJson(json.dump(), paths, why);
        };

        std::string why;
        auto content = read("{}", &why);

        REQUIRE_MESSAGE(content, why);
        REQUIRE((!content->desktop.enabled && !content->desktop.control && content->desktop.ask &&
                 content->desktop.maxMinutes == 60));
        content = read(R"({"enabled":true,"control":true,"ask":false,"max_minutes":5,"max_fps":4})", &why);
        REQUIRE((content && content->desktop.enabled && content->desktop.control && !content->desktop.ask &&
                 content->desktop.maxMinutes == 5 && content->desktop.maxFps == 4));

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
UPDRAFT_CASE(TstLegacyDesk, controlIsTakenAndGivenBack)
UPDRAFT_CASE(TstLegacyDesk, everyEndLetsGo)
UPDRAFT_CASE(TstLegacyDesk, beforeAViewerIsThere)
UPDRAFT_CASE(TstLegacyDesk, theLinkSendsAgain)
UPDRAFT_CASE(TstLegacyDesk, nothingOvertakesTheLinesRequest)
UPDRAFT_CASE(TstLegacyDesk, theLinkGoesByTheComputersSpeed)
UPDRAFT_CASE(TstLegacyDesk, aPressWaitsForItsRelease)
UPDRAFT_CASE(TstLegacyDesk, settings)
