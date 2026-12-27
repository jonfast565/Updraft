// Whole sessions between a console and a machine through a real relay on this computer: who may join, what a hostile
// relay can do, what each scope lets through, and that every way a session ends lets go of the keyboard and mouse.
#include "DeskRig.h"
#include "updraft/desk/Tiles.h"
#include "updraft/tls_openssl/OpenSsl.h"

#include "Files.h"
#include "Sockets.h"
#include "Utility.h"
#include "Test.h"
#include "TestUtil.h"

#include <algorithm>
#include <cstring>
#include <thread>

using namespace desktest;
using std::chrono::milliseconds;

namespace
{

// A relay that is not honest: it may change, repeat, drop or swap what one side sends.
class Tamper final : public Link
{
public:
    using Change = std::function<std::vector<std::string>(int n, std::string m)>;

    Tamper(std::unique_ptr<Link> inner, Change c)
        : m_inner(std::move(inner)),
          m_change(std::move(c))
    {}

    void open(Events e) override { m_inner->open(std::move(e)); }

    void send(std::string m) override
    {
        for (std::string& x : m_change(m_n++, std::move(m)))
        {
            m_inner->send(std::move(x));
        }
    }

    std::size_t queued() const override { return m_inner->queued(); }

    void close() override { m_inner->close(); }

private:
    std::unique_ptr<Link> m_inner;
    Change m_change;
    int m_n = 0;
};

// Says how opening one side of a session went.
std::string tryJoin(RelayLink::Options o)
{
    std::mutex lock;
    std::condition_variable changed;
    std::string result;
    const auto say = [&](const std::string& r)
    {
        {
            const std::lock_guard l(lock);

            if (result.empty())
            {
                result = r;
            }
        }

        changed.notify_all();
    };

    RelayLink link(std::move(o));
    Link::Events e;
    e.opened = [&]
    {
        say("opened");
    };

    e.received = [](const std::string&) {};
    e.closed = [&](const std::string& r)
    {
        say(r);
    };

    link.open(std::move(e));
    std::unique_lock l(lock);
    changed.wait_for(l, std::chrono::seconds(8),
                     [&]
                     {
                         return !result.empty();
                     });
    const std::string r = result;
    l.unlock();
    link.close();
    return r;
}

} // namespace

class TstDeskSession
{
public:
    // Without anybody there: the sign-in screen, a lock and the system's prompts are shown and controlled like anything else.
    void goesOnWhereNobodyIs()
    {
        Rig r({ 320, 200, 1, 60, true });
        std::atomic<int> attention{ 0 };
        r.host.unattended = true;
        r.host.attention = [&attention]
        {
            ++attention;
        };

        r.desktop.setSession(SessionState::NoUser);
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.pictures > 2 && r.welcome;
                            }),
                        r.said());

        for (const SessionState s : { SessionState::Active, SessionState::Secure, SessionState::Locked })
        {
            r.desktop.setSession(s);
            std::this_thread::sleep_for(milliseconds(900));
            int before = 0;

            {
                const std::lock_guard l(r.lock);
                before = r.pictures;
            }

            REQUIRE_MESSAGE(r.waitFor(
                                [&]
                                {
                                    return r.pictures > before + 1;
                                }),
                            r.said());
        }

        for (const std::uint16_t k : { 0xE0, 0xE2, 0x04, 0x4C })
        {
            r.v->send(InputEvent::key(k, true));
        }

        REQUIRE(test::Wait::until(
            [&]
            {
                return attention == 1;
            }));
        const auto typed = r.desktop.injected();
        REQUIRE(std::any_of(typed.begin(), typed.end(),
                            [](const auto& i)
                            {
                                return i.event.usage == 0x04;
                            }));
        REQUIRE(std::none_of(typed.begin(), typed.end(),
                             [](const auto& i)
                             {
                                 return i.event.usage == 0x4C;
                             }));
        REQUIRE(r.desktop.holdsNothing());
        r.desktop.setSession(SessionState::Unknown); // another person's session came to the screen
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.hostEnded == "session-moved";
                            }),
                        r.said());
    }

    // Asked for: the pointer comes by itself, movements come together, and nobody looking means few pictures.
    void aLighterSession()
    {
        Rig r({ 400, 300, 1, 60, true, TestDesktop::Scene::Still, true });
        r.viewer.lighter = true;
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.pictures > 0 && r.welcome && r.look && !r.pointedAt.empty();
                            }),
                        r.said());
        REQUIRE((r.welcome->lighter && r.welcome->pointerApart));
        UPDRAFT_COMPARE(int(r.shown.codec), int(Codec::KeptTiles));
        const int pictures = r.pictures;
        const std::size_t told = r.pointedAt.size();

        for (int i = 0; i < 100; ++i)
        {
            r.v->send(InputEvent::move(0, i / 100.0, 0.5));
        }

        r.v->send(InputEvent::press(MouseButton::Left, true));
        REQUIRE(test::Wait::until(
            [&]
            {
                return !r.desktop.injected().empty() &&
                       r.desktop.injected().back().event.kind == InputEvent::Kind::Button;
            }));
        const auto in = r.desktop.injected();
        UPDRAFT_COMPARE(in.size(), std::size_t(101)); // the whole way, and then the press
        REQUIRE(std::abs((in.end() - 2)->event.x - 0.99) < 1e-4);
        std::this_thread::sleep_for(milliseconds(700));

        {
            const std::lock_guard l(r.lock);
            REQUIRE_MESSAGE((r.pictures == pictures && r.pointedAt.size() == told),
                            r.said()); // it is where the viewer put it: nothing to say
        }

        r.desktop.movePointer(0.1, 0.2); // the person there
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.pointedAt.size() > told && std::abs(r.pointedAt.back().x - 0.1) < 1e-4;
                            }),
                        r.said());
        r.desktop.movePointer(0.1, 0.2, false);
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return !r.pointedAt.back().visible;
                            }),
                        r.said());
        r.desktop.setSession(SessionState::Secure); // nothing of it while the system asks something
        std::this_thread::sleep_for(milliseconds(700));
        const auto places = [&]
        {
            const std::lock_guard l(r.lock);
            return r.pointedAt.size();
        };

        const std::size_t before = places();
        r.desktop.movePointer(0.9, 0.9);
        std::this_thread::sleep_for(milliseconds(500));
        UPDRAFT_COMPARE(places(), before);
        r.desktop.setSession(SessionState::Active);
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.pointedAt.size() > before && r.pointedAt.back().visible;
                            }),
                        r.said());
        r.v->end();
        REQUIRE(r.waitFor(
            [&]
            {
                return !r.hostEnded.empty();
            }));
        UPDRAFT_COMPARE(r.hostEnded, std::string("ended-by-viewer"));
    }

    void fewPicturesWhileNobodyLooks()
    {
        Rig r({ 320, 200, 1, 60, true });
        r.viewer.lighter = true;
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.pictures > 5;
                            }),
                        r.said());
        const auto within = [&](int ms)
        {
            int before = 0;

            {
                const std::lock_guard l(r.lock);
                before = r.pictures;
            }

            std::this_thread::sleep_for(milliseconds(ms));
            const std::lock_guard l(r.lock);
            return r.pictures - before;
        };

        r.v->setWatched(false);
        std::this_thread::sleep_for(milliseconds(300));
        const int hidden = within(2000);
        REQUIRE_MESSAGE((hidden >= 1 && hidden <= 4), hidden);
        r.v->setWatched(true);
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.pictures > 20 + hidden;
                            }),
                        r.said());
    }

    // The messages for it from somebody who did not ask are no mistake to live with.
    void nothingLighterUnlessAskedFor()
    {
        Rig r({ 320, 200, 1, 60, true, TestDesktop::Scene::Still, true });
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.pictures > 0 && r.welcome;
                            }),
                        r.said());
        REQUIRE((!r.welcome->lighter && !r.welcome->pointerApart && !r.look));
        UPDRAFT_COMPARE(int(r.shown.codec), int(Codec::Tiles));
        const int pictures = r.pictures;
        r.v->setWatched(false); // says nothing to such a machine
        r.v->send(InputEvent::move(0, 0.9, 0.9));
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.pictures > pictures;
                            }),
                        r.said()); // the pointer is in the picture
        REQUIRE((r.hostEnded.empty() && r.pointedAt.empty()));
    }

    void picturesInputAndACleanEnd()
    {
        Rig r({ 400, 300, 2, 60, true });
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 5 && r.welcome;
            }));
        UPDRAFT_COMPARE(r.code, r.h->code());
        UPDRAFT_COMPARE(r.seenKey, r.machine.publicKey);
        UPDRAFT_COMPARE(r.welcome->displays.size(), std::size_t(2));
        const Image& shown = *r.shown.image; // smaller when this computer is too busy to keep up
        REQUIRE((shown.width() <= 400 && std::abs(shown.width() * 3 - shown.height() * 4) <= 8));

        r.v->send(InputEvent::move(0, 0.1, 0.1));

        for (int i = 0; i < 50; ++i)
        {
            r.v->send(InputEvent::move(0, 0.2, i / 100.0));
        }

        r.v->send(InputEvent::press(MouseButton::Left, true));
        r.v->send(InputEvent::press(MouseButton::Left, false));
        r.v->send(InputEvent::key(0x04, true));
        REQUIRE(test::Wait::until(
            [&]
            {
                return !r.desktop.injected().empty() && r.desktop.injected().back().event.kind == InputEvent::Kind::Key;
            }));
        const auto in = r.desktop.injected();
        REQUIRE_MESSAGE(in.size() < 12, in.size()); // the moves were merged; the presses were not
        const auto press = std::find_if(in.begin(), in.end(),
                                        [](const auto& i)
                                        {
                                            return i.event.kind == InputEvent::Kind::Button;
                                        });
        REQUIRE(std::abs((press - 1)->event.y - 0.49) < 1e-6); // the press comes after the newest move

        r.v->select(1);
        REQUIRE(r.waitFor(
            [&]
            {
                return r.welcome->display == 1;
            }));
        REQUIRE(!r.desktop.holdsNothing());
        r.v->end();
        REQUIRE(r.waitFor(
            [&]
            {
                return !r.hostEnded.empty();
            }));
        UPDRAFT_COMPARE(r.hostEnded, std::string("ended-by-viewer"));
        REQUIRE(r.desktop.holdsNothing());
        REQUIRE(!r.desktop.capturing());
        REQUIRE(!r.desktop.isOpen());
        UPDRAFT_COMPARE(r.summary->keys, 1);
        UPDRAFT_COMPARE(r.summary->clicks, 1);
        REQUIRE(test::Wait::until(
            [&]
            {
                return r.relay->sessions() == 0;
            })); // used up
    }

    void viewSessionRefusesInputWhateverIsSent()
    {
        Rig r;
        r.host.scope = Scope::View;
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 0;
            }));
        r.v->send(InputEvent::press(MouseButton::Left, true));
        r.v->send(InputEvent::key(0x04, true));
        r.v->send(InputEvent::type("x"));
        r.v->playMacro(R"({"name":"m","steps":[{"key":"a"}]})");
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.notices.size() >= 2;
                            }),
                        r.said());
        UPDRAFT_COMPARE(r.notices[0], std::string("view-only"));
        UPDRAFT_COMPARE(r.notices[1], std::string("macros-off"));
        REQUIRE(r.desktop.injected().empty());
    }

    void everyWayItEndsLetsGo()
    {
        struct Case
        {
            const char* reason;
            std::function<void(Rig&)> cause;
            std::function<void(Rig&)> before;
        };

        const Case cases[] =
        {
            {
                "ended-here",
                [](Rig& r)
                {
                    r.h->end("ended-here");
                },
                {}
            },
            {
                "locked",
                [](Rig& r)
                {
                    r.desktop.setSession(SessionState::Locked);
                },
                {}
            },
            {
                "locked",
                [](Rig& r)
                {
                    r.desktop.setSession(SessionState::Unknown);
                },
                {}
            },
            {
                "disconnected",
                [](Rig& r)
                {
                    r.relay.reset();
                },
                {}
            },
            {
                "disconnected",
                [](Rig& r)
                {
                    r.v.reset();
                },
                {}
            }, // the viewer's own Bye may win the race: see below
            {
                "portal-closed",
                [](Rig& r)
                {
                    r.desktop.endFromSystem("portal-closed");
                },
                {}
            },
            {
                "expired",
                [](Rig&) {},
                [](Rig& r)
                {
                    r.host.longest = milliseconds(900);
                }
            },
        };

        for (const Case& c : cases)
        {
            Rig r;

            if (c.before)
            {
                c.before(r);
            }

            REQUIRE(r.startRelay());
            r.startHost();
            r.startViewer();
            REQUIRE(r.waitFor(
                [&]
                {
                    return r.pictures > 0;
                }));
            r.v->send(InputEvent::key(fleet::Keys::kShift, true));
            r.v->send(InputEvent::press(MouseButton::Right, true));
            REQUIRE(test::Wait::until(
                [&]
                {
                    return r.desktop.injected().size() >= 2;
                }));
            c.cause(r);
            REQUIRE_MESSAGE(r.waitFor(
                                [&]
                                {
                                    return !r.hostEnded.empty();
                                }),
                            c.reason);
            REQUIRE_MESSAGE((r.hostEnded == c.reason || (!r.v && r.hostEnded == "ended-by-viewer")),
                            c.reason << " but " << r.said());
            REQUIRE_MESSAGE(r.desktop.holdsNothing(), c.reason);
            REQUIRE(!r.desktop.capturing());

            if (r.v && r.relay && std::strcmp(c.reason, "disconnected") != 0)
            {
                REQUIRE(r.waitFor(
                    [&]
                    {
                        return !r.viewerEnded.empty();
                    }));
                UPDRAFT_COMPARE(r.viewerEnded, std::string(c.reason)); // the operator is told why
            }
        }
    }

    // A relay that holds everything back cannot keep a key down.
    void aSilentViewerLosesItsKeysThenTheSession()
    {
        bool silent = false; // before the rig, whose threads look at them to the end
        std::mutex lock;
        Rig r;
        r.host.quietRelease = milliseconds(700);
        r.host.quietEnd = milliseconds(2500);
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer(std::make_unique<Tamper>(std::make_unique<RelayLink>(r.link(false)),
                                               [&](int, std::string m)
                                               {
                                                   const std::lock_guard l(lock);
                                                   return silent ? std::vector<std::string>{}
                                                                 : std::vector<std::string>{ std::move(m) };
                                               }));
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 0;
            }));
        r.v->send(InputEvent::key(fleet::Keys::kShift, true));
        REQUIRE(test::Wait::until(
            [&]
            {
                return r.desktop.injected().size() == 1;
            }));

        {
            const std::lock_guard l(lock);
            silent = true;
        }

        REQUIRE(test::Wait::until(
            [&]
            {
                return r.desktop.holdsNothing();
            }));
        REQUIRE(r.hostEnded.empty());
        REQUIRE(r.waitFor(
            [&]
            {
                return !r.hostEnded.empty();
            }));
        UPDRAFT_COMPARE(r.hostEnded, std::string("timeout"));
    }

    void aHostileRelayIsNoticed()
    {
        using V = std::vector<std::string>;

        const std::pair<const char*, Tamper::Change> cases[] =
        {
            {
                "changed",
                [](int n, std::string m)
                {
                    if (n == 3)
                    {
                        m[m.size() / 2] = char(m[m.size() / 2] ^ 1);
                    }

                    return V{ m };
                }
            },
            {
                "repeated",
                [](int n, std::string m)
                {
                    return n == 3 ? V{ m, m } : V{ m };
                }
            },
            {
                "dropped",
                [](int n, std::string m)
                {
                    return n == 3 ? V{} : V{ m };
                }
            },
        };

        for (const auto& [what, change] : cases)
        {
            for (const bool fromHost : { true, false })
            {
                Rig r;
                REQUIRE(r.startRelay());
                auto bent = std::make_unique<Tamper>(std::make_unique<RelayLink>(r.link(fromHost)), change);
                r.startHost(fromHost ? std::move(bent) : nullptr);
                r.startViewer(fromHost ? nullptr : std::move(bent));
                const std::string& ended = fromHost ? r.viewerEnded : r.hostEnded;
                REQUIRE_MESSAGE(r.waitFor(
                                    [&]
                                    {
                                        return !ended.empty();
                                    }),
                                what);
                REQUIRE_MESSAGE(ended == "tampered", what << ": " << ended);
            }
        }
    }

    void onlyThisMachineAndThisViewer()
    {
        { // another machine's key than the one it was vouched for with
            Rig r;
            r.viewer.expectedKey = base::Crypto::generateKeyPair().publicKey;
            REQUIRE(r.startRelay());
            r.startHost();
            r.startViewer();
            REQUIRE(r.waitFor(
                [&]
                {
                    return !r.viewerEnded.empty();
                }));
            UPDRAFT_COMPARE(r.viewerEnded, std::string("key-changed"));
            REQUIRE((r.code.empty() && r.pictures == 0 && !r.live));
        }

        { // that key itself is welcome
            Rig r;
            r.viewer.expectedKey = r.machine.publicKey;
            REQUIRE(r.startRelay());
            r.startHost();
            r.startViewer();
            REQUIRE(r.waitFor(
                [&]
                {
                    return r.pictures > 0;
                }));
        }

        { // a signature for another machine
            Rig r;
            r.viewer.machineId = "x";
            REQUIRE(r.startRelay());
            r.startHost();
            r.machineId = std::string(64, 'b');
            r.startViewer();
            REQUIRE(r.waitFor(
                [&]
                {
                    return !r.viewerEnded.empty();
                }));
            UPDRAFT_COMPARE(r.viewerEnded, std::string("not-the-machine"));
        }

        { // someone with the ticket but not the grant's key: it cannot make a single valid message
            Rig r;
            REQUIRE(r.startRelay());
            r.startHost();
            r.viewer.keys = Handshake::KeyPair::make();
            // the machine's signature names the real viewer, so an impostor must skip that check: speak to the relay directly
            RelayLink impostor(r.link(false));
            Link::Events e;
            std::string fake;
            e.received = [&](const std::string& m)
            {
                const auto hello = Handshake::decode(m);
                auto keys = hello ? Handshake::viewer(r.viewer.keys, hello->hostKey, "t") : std::nullopt;
                if (keys)
                {
                    impostor.send(keys->channel.seal(Wire::encode(Messages::Ready
                    {
                        { Codec::Tiles },
                        60
                    })));
                }
            };

            e.closed = [](const std::string&) {};
            impostor.open(std::move(e));
            REQUIRE(r.waitFor(
                [&]
                {
                    return !r.hostEnded.empty();
                }));
            UPDRAFT_COMPARE(r.hostEnded, std::string("tampered"));
            REQUIRE(!r.live);
            REQUIRE(!r.desktop.capturing());
            impostor.close();
        }
    }

    // The relay (or anyone in the grant's way) answers the first connection itself, with a key of its own. The operator
    // sees a picture and another code than the machine's banner; nothing they do is sent until they say it matches.
    void aRelayPosingAsTheMachineGetsNoInput()
    {
        Rig r;
        r.viewer.expectedKey.clear();
        REQUIRE(r.startRelay());
        const auto posing = base::Crypto::generateKeyPair();
        TestDesktop fake(TestDesktop::Options
        {
            320,
            200,
            1,
            60,
            true
        });
        r.host.session = r.session;
        r.host.viewerKey = r.viewer.keys.publicKey; // from the signed command, which the relay can read
        r.host.machineId = r.machineId;
        HostSession real(r.desktop, r.host, {}); // the machine itself, which never gets through
        HostSession impostor(fake, r.host, {});
        const std::string t =
            fleet::SessionProof::text(r.session, r.viewer.keys.publicKey, impostor.publicKey(), r.machineId);
        impostor.start(
        {
            posing.publicKey, updraft::Signature::make(updraft::DocumentKind::Session, t, posing.secretKey)->signature
        },
                       std::make_unique<RelayLink>(r.link(true)));
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 3;
            }));
        REQUIRE(!r.known);
        REQUIRE(!r.v->trusted());
        REQUIRE(r.code != real.code()); // the two screens differ, and only the operator can say so
        r.v->send(InputEvent::type("secret"));
        r.v->send(InputEvent::press(MouseButton::Left, true));
        r.v->playMacro(R"({"name":"m","steps":[{"text":"secret"}]})");
        std::this_thread::sleep_for(milliseconds(400));
        REQUIRE(fake.injected().empty());
        r.v->confirm();
        r.v->send(InputEvent::key(0x04, true));
        REQUIRE(test::Wait::until(
            [&]
            {
                return fake.injected().size() == 1;
            })); // only what came after
    }

    // A machine that sends pictures faster than they can be decoded, whatever the acknowledgements say.
    void aFloodOfPicturesEndsTheSession()
    {
        const auto keys = Handshake::KeyPair::make(), hostKeys = Handshake::KeyPair::make();
        const auto machine = base::Crypto::generateKeyPair();
        const std::string s(32, 'a'), t = fleet::SessionProof::text(s, keys.publicKey, hostKeys.publicKey, "m");

        struct Direct final : Link
        {
            Events e;
            std::atomic<bool> open_{ false }; // e is set: open() runs on the session's thread

            void open(Events x) override
            {
                e = std::move(x);
                open_ = true;
            }

            void send(std::string) override {}

            std::size_t queued() const override { return 0; }

            void close() override {}
        };

        auto link = std::make_unique<Direct>();
        Direct* d = link.get();
        std::atomic<bool> hold{ true };
        std::string ended;
        std::mutex lock;
        ViewerSession::Options o;
        o.session = s;
        o.machineId = "m";
        o.keys = keys;
        o.codecs = { Codec::Tiles };
        ViewerSession::Events e;
        e.picture = [&](const ViewerSession::Shown&)
        {
            while (hold)
            {
                std::this_thread::sleep_for(milliseconds(2));
            }
        }; // a slow computer

        e.ended = [&](const std::string& r)
        {
            const std::lock_guard l(lock);
            ended = r;
        };

        ViewerSession v(std::move(link), std::move(o), std::move(e));
        v.start();
        REQUIRE(test::Wait::until(
            [&]
            {
                return d->open_.load();
            }));
        auto host = Handshake::host(hostKeys, keys.publicKey, t);
        d->e.received(Handshake::encode(
            {
                hostKeys.publicKey, machine.publicKey,
                updraft::Signature::make(updraft::DocumentKind::Session, t, machine.secretKey)->signature
            }));
        TilesEncoder enc;
        std::string why;
        const auto p = enc.encode({ TestDesktop::pattern(640, 400, 0, 0), {}, {} }, true, &why);
        REQUIRE(p->data.size() < Messages::kChunk);

        for (std::uint32_t n = 1; n <= 200; ++n)
        {
            d->e.received(host->channel.seal(Wire::encode(
                Messages::Video
                {
                    n,
                    Codec::Tiles,
                    true,
                    640,
                    400,
                    0,
                    std::uint32_t(p->data.size()),
                    0,
                    p->data
                })));
        }

        hold = false;
        REQUIRE(test::Wait::until(
            [&]
            {
                const std::lock_guard l(lock);
                return !ended.empty();
            }));
        UPDRAFT_COMPARE(ended, std::string("protocol"));
    }

    // A viewer that asks and asks and never reads: the answers do not pile up in the machine.
    void aFloodOfPingsIsNotAnswered()
    {
        struct Stuck final : Link
        { // takes everything and passes nothing on
            Events e;
            std::atomic<std::size_t> held{ 0 };
            std::atomic<int> sent{ 0 };
            std::string hello;

            void open(Events x) override
            {
                e = std::move(x);
                e.opened();
            }

            void send(std::string m) override
            {
                if (sent++ == 0)
                {
                    hello = m;
                }

                held += m.size();
            }

            std::size_t queued() const override { return held; }

            void close() override {}
        };

        TestDesktop desktop(TestDesktop::Options
        {
            320,
            200,
            1,
            30,
            false
        });
        const auto keys = Handshake::KeyPair::make();
        HostSession::Options o;
        o.session = std::string(32, 'a');
        o.viewerKey = keys.publicKey;
        o.machineId = "m";
        o.codecs = { Codec::Tiles };
        HostSession h(desktop, o, {});
        auto link = std::make_unique<Stuck>();
        Stuck* d = link.get();
        h.start({ std::string(32, 'k'), std::string(64, 's') }, std::move(link));
        REQUIRE(test::Wait::until(
            [&]
            {
                return d->sent == 1;
            }));
        auto v = Handshake::viewer(keys, h.publicKey(),
                                   fleet::SessionProof::text(o.session, keys.publicKey, h.publicKey(), "m"));
        d->e.received(v->channel.seal(Wire::encode(Messages::Ready
        {
            { Codec::Tiles },
            30
        })));

        for (int i = 0; i < 100000; ++i)
        {
            d->e.received(v->channel.seal(Wire::encode(Messages::Ping
            {
                1
            })));
        }

        REQUIRE_MESSAGE(d->held < 5 * Messages::kChunk + 1024 * 1024, d->held.load());
    }

    void aLockStopsPicturesAtOnce()
    {
        Rig r({ 320, 200, 1, 60, true });
        std::atomic<bool> locked{ false };
        std::atomic<int> after{ 0 };
        std::atomic<std::uint64_t> lockedAt{ 0 };
        r.onPicture = [&](const ViewerSession::Shown& s)
        {
            if (locked && s.captured > lockedAt)
            {
                ++after;
            }
        };

        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 10;
            }));
        r.desktop.setSession(SessionState::Locked);
        lockedAt = std::uint64_t(
            std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count());
        locked = true;
        REQUIRE(r.waitFor(
            [&]
            {
                return !r.hostEnded.empty();
            }));
        std::this_thread::sleep_for(milliseconds(100));
        UPDRAFT_COMPARE(after.load(), 0); // nothing that was on the screen after it was locked
        UPDRAFT_COMPARE(r.hostEnded, std::string("locked"));
    }

    // UAC's prompt: what was held cannot be let go behind it, so it is when the desktop is back. The time still runs.
    void aSystemPromptNeitherKeepsKeysNorTheSession()
    {
        Rig r;
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 0;
            }));
        r.v->send(InputEvent::key(fleet::Keys::kShift, true));
        REQUIRE(test::Wait::until(
            [&]
            {
                return !r.desktop.holdsNothing();
            }));
        r.desktop.refuseReleases(true);
        r.desktop.setSession(SessionState::Secure);
        std::this_thread::sleep_for(milliseconds(900));
        REQUIRE(!r.desktop.holdsNothing()); // still pending, not forgotten
        r.desktop.refuseReleases(false);
        r.desktop.setSession(SessionState::Active);
        REQUIRE(test::Wait::until(
            [&]
            {
                return r.desktop.holdsNothing();
            }));
        REQUIRE(r.hostEnded.empty());

        Rig shorter;
        shorter.host.longest = milliseconds(1200);
        REQUIRE(shorter.startRelay());
        shorter.startHost();
        shorter.startViewer();
        REQUIRE_MESSAGE(shorter.waitFor(
                            [&]
                            {
                                return shorter.pictures > 0;
                            }),
                        shorter.said());
        shorter.desktop.setSession(SessionState::Secure);
        REQUIRE(shorter.waitFor(
            [&]
            {
                return !shorter.hostEnded.empty();
            },
            5000));
        UPDRAFT_COMPARE(shorter.hostEnded, std::string("expired"));
    }

    void endStopsAMacroAtOnce()
    {
        Rig r;
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 0;
            }));
        r.v->playMacro(R"({"name":"m","repeat":1000,"steps":[{"text":"aaaaaaaaaa"}]})");
        REQUIRE(test::Wait::until(
            [&]
            {
                return r.desktop.injected().size() > 5;
            }));
        r.h->end("ended-here");
        const std::size_t then = r.desktop.injected().size();
        REQUIRE(r.waitFor(
            [&]
            {
                return !r.hostEnded.empty();
            }));
        REQUIRE_MESSAGE(r.desktop.injected().size() <= then + 1,
                        (r.desktop.injected().size() - then)); // one may have been on its way
    }

    void relayLetsInOneOfEachWithItsTicket()
    {
        Rig r;
        RelayServer::Options o;
        o.maxSessions = 2;
        REQUIRE(r.startRelay(o));
        r.startHost();
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 0;
            }));
        UPDRAFT_COMPARE(tryJoin(r.link(false)), std::string("taken")); // a second viewer
        UPDRAFT_COMPARE(tryJoin(r.link(true)), std::string("taken"));
        auto bad = r.link(false);
        bad.ticket = fleet::RelayTicket::agent("report", r.session); // the other side's ticket
        UPDRAFT_COMPARE(tryJoin(bad), std::string("refused"));
        bad.ticket = "admin";
        UPDRAFT_COMPARE(tryJoin(bad), std::string("refused"));
        auto unknown = r.link(false);
        unknown.session = fleet::DesktopGrant::newSession();
        unknown.ticket = fleet::RelayTicket::viewer("admin", unknown.session);
        UPDRAFT_COMPARE(tryJoin(unknown), std::string("refused")); // no signed command brought this session

        const auto later = base::Time::now() + std::chrono::minutes(1);
        REQUIRE(r.relay->allow(unknown.session, later));
        REQUIRE(!r.relay->allow(fleet::DesktopGrant::newSession(), later)); // the limit
        REQUIRE(!r.relay->allow("nonsense", later));
        r.v->end();
        REQUIRE(r.waitFor(
            [&]
            {
                return !r.hostEnded.empty();
            }));
        auto again = r.link(false);
        REQUIRE(test::Wait::until(
            [&]
            {
                return r.relay->sessions() == 1;
            }));
        UPDRAFT_COMPARE(tryJoin(again), std::string("refused")); // a session is used once
    }

    // One side sends far more than the other takes: the relay stops reading, and goes on from inside its own writes.
    // Every message still arrives, whole and in order.
    void relayHoldsBackAndGoesOn()
    {
        Rig r;
        RelayServer::Options o;
        o.maxQueued = 300 * 1024;
        REQUIRE(r.startRelay(o));
        constexpr int kMessages = 300;
        const auto message = [](int n)
        {
            return std::to_string(n) + ":" + std::string(std::size_t(100 + (n * 7919) % 200000), char('a' + n % 26));
        };

        std::mutex lock;
        std::condition_variable changed;
        int got = 0;
        bool wrong = false, closed = false;
        RelayLink from(r.link(true)), to(r.link(false));
        Link::Events in, out;
        in.received = [&](const std::string& m)
        {
            if (got % 10 == 0)
            {
                std::this_thread::sleep_for(milliseconds(20)); // a slow reader: the relay's writes have to wait
            }

            const std::lock_guard l(lock);
            wrong = wrong || m != message(got);
            ++got;
            changed.notify_all();
        };

        in.closed = out.closed = [&](const std::string&)
        {
            const std::lock_guard l(lock);
            closed = true;
            changed.notify_all();
        };
        to.open(std::move(in));
        from.open(std::move(out));

        for (int n = 0; n < kMessages; ++n)
        {
            from.send(message(n));
        }

        {
            std::unique_lock l(lock);
            changed.wait_for(l, std::chrono::seconds(20),
                             [&]
                             {
                                 return got == kMessages || closed;
                             });
            UPDRAFT_COMPARE(got, kMessages);
            REQUIRE(!wrong);
        }

        from.close();
        to.close();
    }

    // A link's own thread answers while another one sends: what goes out is in the order of the calls, as sealed records need.
    void messagesOfTwoThreadsKeepTheirOrder()
    {
        Rig r;
        REQUIRE(r.startRelay());
        constexpr int kMessages = 2000;
        std::mutex sending, lock;
        std::condition_variable changed;
        int next = 0, got = 0;
        bool wrong = false, closed = false;
        RelayLink one(r.link(true)), other(r.link(false));
        const auto sendNext = [&]
        {
            const std::lock_guard l(sending);

            if (next < kMessages)
            {
                one.send(std::to_string(next++));
            }
        };

        Link::Events mine, theirs;
        mine.received = [&](const std::string&)
        {
            sendNext();
            std::this_thread::sleep_for(milliseconds(1)); // still busy while the other thread sends
        };

        theirs.received = [&](const std::string& m)
        {
            other.send("answer");
            const std::lock_guard l(lock);
            wrong = wrong || m != std::to_string(got);

            if (++got == kMessages)
            {
                changed.notify_all();
            }
        };

        mine.closed = theirs.closed = [&](const std::string&)
        {
            const std::lock_guard l(lock);
            closed = true;
            changed.notify_all();
        };
        other.open(std::move(theirs));
        one.open(std::move(mine));

        for (int n = 0; n < kMessages; ++n)
        {
            sendNext();
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }

        {
            std::unique_lock l(lock);
            changed.wait_for(l, std::chrono::seconds(20),
                             [&]
                             {
                                 return got == kMessages || closed;
                             });
            UPDRAFT_COMPARE(got, kMessages);
            REQUIRE(!wrong);
        }

        one.close();
        other.close();
    }

    void relayClosesAtTheEndOfTheGrant()
    {
        Rig r;
        REQUIRE(r.startRelay());
        r.session = fleet::DesktopGrant::newSession();
        REQUIRE(r.relay->allow(r.session, base::Time::now() + milliseconds(1500)));
        r.startHost();
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 0;
            }));
        REQUIRE(r.waitFor(
            [&]
            {
                return !r.hostEnded.empty() && !r.viewerEnded.empty();
            }));
        UPDRAFT_COMPARE(r.hostEnded, std::string("disconnected"));
        UPDRAFT_COMPARE(r.relay->sessions(), std::size_t(1)); // the one startRelay() allowed, never joined
    }

    void relayWantsTlsOffThisMachine()
    {
        std::string err;
        RelayServer::Options o;
        o.bindAddress = "0.0.0.0";
        Rig r;
        REQUIRE(!r.startRelay(o, &err));
        REQUIRE_MESSAGE(err.find("without TLS") != std::string::npos, err);
        RelayServer::Options none;
        REQUIRE(!RelayServer(none).start(&err));
        REQUIRE(err.find("key") != std::string::npos);
    }

    void overTls()
    {
        test::TempDir dir;
        RelayServer::Options o;
        o.tlsCert = dir.filePath("c.pem");
        o.tlsKey = dir.filePath("k.pem");
        std::string err;
        REQUIRE_MESSAGE(tls::OpenSsl::writeSelfSigned(o.tlsCert, o.tlsKey, &err), err);
        Rig r;
        REQUIRE_MESSAGE(r.startRelay(o, &err), err);
        const auto trusting = [&](bool agent)
        {
            auto l = r.link(agent);
            l.caFile = o.tlsCert;
            return std::make_unique<RelayLink>(l);
        };

        UPDRAFT_COMPARE(tryJoin(r.link(false)), std::string("tls")); // the system does not trust this certificate
        r.startHost(trusting(true));
        r.startViewer(trusting(false));
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 3;
            }));
    }

    // Whatever arrives at the relay's port, it answers or hangs up, and serves the next one.
    void relaySurvivesGarbage()
    {
        Rig r;
        REQUIRE(r.startRelay());

        test::Random rng(0xDE5C);
        const std::string seed =
            "GET /v1/desk/" + r.session +
            "/viewer HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\nAuthorization: Bearer " +
            fleet::RelayTicket::viewer("admin", r.session) + "\r\n\r\n\x82\x85\x01\x02\x03\x04hello";
        for (int i = 0; i < 150; ++i)
        {
            std::string m = seed;

            for (int k = 0; k < 3; ++k)
            {
                m[rng.bounded(std::uint32_t(m.size()))] = char(rng.bounded(256u));
            }

            std::string err;
            const auto fd = test::Net::connect("127.0.0.1", r.relay->port(), &err);
            REQUIRE_MESSAGE(fd != test::Net::invalid, err);
            test::Net::send(fd, m.data(), m.size());
            test::Net::close(fd);
        }

        // a mutated request may have taken the viewer's place until its socket is gone
        REQUIRE(test::Wait::until(
            [&]
            {
                return tryJoin(r.link(false)) == "opened";
            }));
        r.startHost();
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 0 || !r.viewerEnded.empty();
            }));
        REQUIRE_MESSAGE(r.pictures > 0, r.viewerEnded);
    }

    void macrosPlayInASession()
    {
        Rig r;
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.pictures > 0 && r.welcome;
            }));
        REQUIRE(r.welcome->macros);
        r.v->playMacro(R"({"name":"m","steps":[{"jump":1}]})");
        REQUIRE(r.waitFor(
            [&]
            {
                return r.notices.size() == 1;
            }));
        UPDRAFT_COMPARE(r.notices[0], std::string("macro-invalid"));
        r.v->playMacro(R"({"name":"m","steps":[{"move":[0.5,0.5]},{"text":"hi"},{"key":"enter"}]})");
        REQUIRE(r.waitFor(
            [&]
            {
                return !r.macros.empty() && !r.macros.back().running;
            }));
        UPDRAFT_COMPARE(r.macros.back().reason, std::string("done"));
        UPDRAFT_COMPARE(r.macros.back().steps, 3u);
        r.v->playMacro(R"({"name":"m","steps":[{"press":"shift"},{"wait":60000},{"release":"shift"}]})");
        REQUIRE(test::Wait::until(
            [&]
            {
                return !r.desktop.holdsNothing();
            }));
        r.v->stopMacro();
        REQUIRE(r.waitFor(
            [&]
            {
                return !r.macros.back().running && r.macros.back().reason == "ended-by-viewer";
            }));
        REQUIRE(r.desktop.holdsNothing());
    }

    void notAllowedByTheSystem()
    {
        Rig r;
        Permissions p;
        p.control = "no";
        r.desktop.setPermissions(p);
        REQUIRE(r.startRelay());
        r.startHost();
        REQUIRE(r.waitFor(
            [&]
            {
                return !r.hostEnded.empty();
            }));
        UPDRAFT_COMPARE(r.hostEnded, std::string("no-permission"));
    }

    // Two people at one mouse: the one there waits, from the first thing the other does until the session is over.
    void theirOwnInputWaitsWhileSomebodyControls()
    {
        Rig r;
        r.host.hold = true;
        REQUIRE(r.startRelay());
        r.startHost();
        r.startViewer();
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.pictures > 1 && r.welcome;
                            }),
                        r.said());
        std::this_thread::sleep_for(milliseconds(900));
        REQUIRE((r.desktop.useLocally() && r.held.empty())); // only looked at so far
        const auto last = [&]
        {
            const std::lock_guard l(r.lock);
            return r.held.empty()                      ? std::string("none")
                   : r.held.back() == LocalInput::Held ? "held"
                   : r.held.back() == LocalInput::Free ? "free"
                                                       : "cannot";
        };

        r.v->send(InputEvent::move(0, 0.5, 0.5));
        REQUIRE(test::Wait::until(
            [&]
            {
                return last() == "held";
            }));
        REQUIRE((!r.desktop.useLocally() && !r.desktop.pressLocally(4, true) && !r.desktop.pressLocally(4, false)));
        r.v->playMacro(R"({"name":"m","steps":[{"wait":900},{"key":"a"}]})"); // nothing of theirs pauses it
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return !r.macros.empty();
                            }),
                        r.said());
        REQUIRE(!r.desktop.useLocally());
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return !r.macros.back().running;
                            }),
                        r.said());
        REQUIRE(std::none_of(r.macros.begin(), r.macros.end(),
                             [](const auto& m)
                             {
                                 return m.paused;
                             }));
        r.v->holdLocal(false); // for a password
        REQUIRE(test::Wait::until(
            [&]
            {
                return last() == "free";
            }));
        REQUIRE(r.desktop.useLocally());
        r.v->holdLocal(true);
        REQUIRE(test::Wait::until(
            [&]
            {
                return last() == "held";
            }));

        for (int i = 0; i < 3; ++i)
        {
            for (const bool down : { true, false })
            {
                r.desktop.pressLocally(0x29, down);
            }
        }

        REQUIRE(r.desktop.useLocally());
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.hostEnded == "ended-here" && r.viewerEnded == "ended-here";
                            }),
                        r.said());
        REQUIRE((r.heldThere.size() == 3 && r.heldThere[0] == LocalInput::Held && r.heldThere[1] == LocalInput::Free &&
                 r.heldThere[2] == LocalInput::Held));
    }

    // Whoever controls it is gone: the person there gets their mouse back before the session ends. And where it is off or can't be done.
    void theirInputComesBackWithoutTheViewer()
    {
        {
            Rig r;
            r.host.hold = true;
            r.host.quietRelease = milliseconds(700);
            r.host.quietEnd = std::chrono::seconds(30);
            REQUIRE(r.startRelay());
            r.startHost();
            std::atomic<bool> gone{ false };
            r.startViewer(std::make_unique<Tamper>(std::make_unique<RelayLink>(r.link(false)),
                                                   [&gone](int, std::string m)
                                                   {
                                                       return gone ? std::vector<std::string>{}
                                                                   : std::vector<std::string>{ std::move(m) };
                                                   }));
            REQUIRE_MESSAGE(r.waitFor(
                                [&]
                                {
                                    return r.welcome.has_value();
                                }),
                            r.said());
            r.v->send(InputEvent::press(MouseButton::Left, true));
            REQUIRE(r.waitFor(
                [&]
                {
                    return !r.heldThere.empty() && r.heldThere.back() == LocalInput::Held;
                }));
            gone = true;
            REQUIRE(r.waitFor(
                [&]
                {
                    return r.heldThere.back() == LocalInput::Free;
                }));
            REQUIRE((r.desktop.useLocally() && r.desktop.holdsNothing() && r.hostEnded.empty()));
            r.v.reset();
        }

        for (const bool off : { true, false })
        {
            Rig r;
            r.host.hold = !off;
            r.desktop.cannotHold();
            REQUIRE(r.startRelay());
            r.startHost();
            r.startViewer();
            REQUIRE_MESSAGE(r.waitFor(
                                [&]
                                {
                                    return r.welcome.has_value();
                                }),
                            r.said());
            r.v->send(InputEvent::move(0, 0.5, 0.5));
            std::this_thread::sleep_for(milliseconds(1200));
            REQUIRE(r.desktop.useLocally());
            const std::lock_guard l(r.lock);
            REQUIRE((off ? r.held.empty() : r.held == std::vector<LocalInput>{ LocalInput::Cannot }));
        }
    }
};

UPDRAFT_CASE(TstDeskSession, picturesInputAndACleanEnd)
UPDRAFT_CASE(TstDeskSession, goesOnWhereNobodyIs)
UPDRAFT_CASE(TstDeskSession, aLighterSession)
UPDRAFT_CASE(TstDeskSession, fewPicturesWhileNobodyLooks)
UPDRAFT_CASE(TstDeskSession, nothingLighterUnlessAskedFor)
UPDRAFT_CASE(TstDeskSession, viewSessionRefusesInputWhateverIsSent)
UPDRAFT_CASE(TstDeskSession, everyWayItEndsLetsGo)
UPDRAFT_CASE(TstDeskSession, aSilentViewerLosesItsKeysThenTheSession)
UPDRAFT_CASE(TstDeskSession, aHostileRelayIsNoticed)
UPDRAFT_CASE(TstDeskSession, onlyThisMachineAndThisViewer)
UPDRAFT_CASE(TstDeskSession, aRelayPosingAsTheMachineGetsNoInput)
UPDRAFT_CASE(TstDeskSession, aFloodOfPicturesEndsTheSession)
UPDRAFT_CASE(TstDeskSession, aFloodOfPingsIsNotAnswered)
UPDRAFT_CASE(TstDeskSession, aLockStopsPicturesAtOnce)
UPDRAFT_CASE(TstDeskSession, aSystemPromptNeitherKeepsKeysNorTheSession)
UPDRAFT_CASE(TstDeskSession, endStopsAMacroAtOnce)
UPDRAFT_CASE(TstDeskSession, relayLetsInOneOfEachWithItsTicket)
UPDRAFT_CASE(TstDeskSession, relayHoldsBackAndGoesOn)
UPDRAFT_CASE(TstDeskSession, relayClosesAtTheEndOfTheGrant)
UPDRAFT_CASE(TstDeskSession, relayWantsTlsOffThisMachine)
UPDRAFT_CASE(TstDeskSession, messagesOfTwoThreadsKeepTheirOrder)
UPDRAFT_CASE(TstDeskSession, overTls)
UPDRAFT_CASE(TstDeskSession, relaySurvivesGarbage)
UPDRAFT_CASE(TstDeskSession, macrosPlayInASession)
UPDRAFT_CASE(TstDeskSession, notAllowedByTheSystem)
UPDRAFT_CASE(TstDeskSession, theirOwnInputWaitsWhileSomebodyControls)
UPDRAFT_CASE(TstDeskSession, theirInputComesBackWithoutTheViewer)
