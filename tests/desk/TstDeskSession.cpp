// Whole sessions between a console and a machine through a real relay on this computer: who may join, what a hostile
// relay can do, what each scope lets through, and that every way a session ends lets go of the keyboard and mouse.
#include "Rig.h"
#include "support/Net.h"
#include "support/Random.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "Tamper.h"
#include "updraft/desk/TilesEncoder.h"
#include "updraft/fleet/Keys.h"
#include "updraft/tls_openssl/OpenSsl.h"

#include <algorithm>
#include <cstring>
#include <thread>
#ifdef _WIN32
#include <process.h>
#endif

using namespace desktest;
using std::chrono::milliseconds;

namespace
{

// Says how opening one side of a session went.
std::string tryJoin(RelayLink::Options o)
{
    std::mutex lock;
    std::condition_variable changed;
    std::string result;

    const auto say = [&](const std::string& r)
    {
        {
            const std::lock_guard guard(lock);

            if (result.empty())
            {
                result = r;
            }
        }

        changed.notify_all();
    };

    RelayLink link(std::move(o));
    Link::Events events;

    events.opened = [&]
    {
        say("opened");
    };

    events.received = [](const std::string&) {};

    events.closed = [&](const std::string& r)
    {
        say(r);
    };

    link.open(std::move(events));

    std::unique_lock guard(lock);

    const auto hasEnded = [&]
    {
        return !result.empty();
    };

    changed.wait_for(guard, std::chrono::seconds(8), hasEnded);

    const std::string text = result;

    guard.unlock();
    link.close();
    return text;
}

}

class TstDeskSession
{
public:
    // Without anybody there: the sign-in screen, a lock and the system's prompts are shown and controlled like anything
    // else.
    void goesOnWhereNobodyIs()
    {
        Rig rig({ 320, 200, 1, 60, true });
        std::atomic<int> attention{ 0 };
        rig.host.unattended = true;

        rig.host.attention = [&attention]
        {
            ++attention;
        };

        rig.desktop.setSession(SessionState::NoUser);
        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 2 && rig.welcome;
        };

        REQUIRE_MESSAGE(rig.waitFor(done), rig.said());

        for (const SessionState s : { SessionState::Active, SessionState::Secure, SessionState::Locked })
        {
            rig.desktop.setSession(s);
            std::this_thread::sleep_for(milliseconds(900));

            int before = 0;

            {
                const std::lock_guard guard(rig.lock);

                before = rig.pictures;
            }

            const auto hasNewPicture = [&]
            {
                return rig.pictures > before + 1;
            };

            REQUIRE_MESSAGE(rig.waitFor(hasNewPicture), rig.said());
        }

        for (const std::uint16_t k : { 0xE0, 0xE2, 0x04, 0x4C })
        {
            rig.v->send(InputEvent::key(k, true));
        }

        const auto hasAttention = [&]
        {
            return attention == 1;
        };

        REQUIRE(test::Wait::until(hasAttention));

        const auto typed = rig.desktop.injected();

        const auto matches = [](const auto& i)
        {
            return i.event.usage == 0x04;
        };

        REQUIRE(std::ranges::any_of(typed, matches));

        const auto isDeleteKey = [](const auto& i)
        {
            return i.event.usage == 0x4C;
        };

        REQUIRE(std::ranges::none_of(typed, isDeleteKey));
        REQUIRE(rig.desktop.holdsNothing());
        rig.desktop.setSession(SessionState::Unknown); // another person's session came to the screen

        const auto hasMoved = [&]
        {
            return rig.hostEnded == "session-moved";
        };

        REQUIRE_MESSAGE(rig.waitFor(hasMoved), rig.said());
    }

    // Asked for: the pointer comes by itself, movements come together, and nobody looking means few pictures.
    void aLighterSession()
    {
        Rig rig({ 400, 300, 1, 60, true, TestDesktop::Scene::Still, true });
        rig.viewer.lighter = true;

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 0 && rig.welcome && rig.look && !rig.pointedAt.empty();
        };

        REQUIRE_MESSAGE(rig.waitFor(done), rig.said());
        REQUIRE((rig.welcome->lighter && rig.welcome->pointerApart));
        UPDRAFT_COMPARE(int(rig.shown.codec), int(Codec::KeptTiles));

        const int pictures = rig.pictures;
        const std::size_t told = rig.pointedAt.size();

        for (int i = 0; i < 100; ++i)
        {
            rig.v->send(InputEvent::move(0, i / 100.0, 0.5));
        }

        rig.v->send(InputEvent::press(MouseButton::Left, true));

        const auto hasTyped = [&]
        {
            return !rig.desktop.injected().empty() &&
                   rig.desktop.injected().back().event.kind == InputEvent::Kind::Button;
        };

        REQUIRE(test::Wait::until(hasTyped));

        const auto in = rig.desktop.injected();

        UPDRAFT_COMPARE(in.size(), std::size_t(101)); // the whole way, and then the press
        REQUIRE(std::abs((in.end() - 2)->event.x - 0.99) < 1e-4);
        std::this_thread::sleep_for(milliseconds(700));

        {
            const std::lock_guard guard(rig.lock);

            REQUIRE_MESSAGE((rig.pictures == pictures && rig.pointedAt.size() == told),
                            rig.said()); // it is where the viewer put it: nothing to say
        }

        rig.desktop.movePointer(0.1, 0.2); // the person there

        const auto isPointerSeen = [&]
        {
            return rig.pointedAt.size() > told && std::abs(rig.pointedAt.back().x - 0.1) < 1e-4;
        };

        REQUIRE_MESSAGE(rig.waitFor(isPointerSeen), rig.said());
        rig.desktop.movePointer(0.1, 0.2, false);

        const auto isPointerHidden = [&]
        {
            return !rig.pointedAt.back().visible;
        };

        REQUIRE_MESSAGE(rig.waitFor(isPointerHidden), rig.said());
        rig.desktop.setSession(SessionState::Secure); // nothing of it while the system asks something
        std::this_thread::sleep_for(milliseconds(700));

        const auto places = [&]
        {
            const std::lock_guard guard(rig.lock);

            return rig.pointedAt.size();
        };

        const std::size_t before = places();

        rig.desktop.movePointer(0.9, 0.9);
        std::this_thread::sleep_for(milliseconds(500));
        UPDRAFT_COMPARE(places(), before);
        rig.desktop.setSession(SessionState::Active);

        const auto isPointerBack = [&]
        {
            return rig.pointedAt.size() > before && rig.pointedAt.back().visible;
        };

        REQUIRE_MESSAGE(rig.waitFor(isPointerBack), rig.said());
        rig.v->end();

        const auto hasEnded = [&]
        {
            return !rig.hostEnded.empty();
        };

        REQUIRE(rig.waitFor(hasEnded));
        UPDRAFT_COMPARE(rig.hostEnded, std::string("ended-by-viewer"));
    }

    void fewPicturesWhileNobodyLooks()
    {
        Rig rig({ 320, 200, 1, 60, true });
        rig.viewer.lighter = true;

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 5;
        };

        REQUIRE_MESSAGE(rig.waitFor(done), rig.said());

        const auto within = [&](int ms)
        {
            int before = 0;

            {
                const std::lock_guard guard(rig.lock);

                before = rig.pictures;
            }

            std::this_thread::sleep_for(milliseconds(ms));

            const std::lock_guard guard(rig.lock);

            return rig.pictures - before;
        };

        rig.v->setWatched(false);
        std::this_thread::sleep_for(milliseconds(300));

        const int hidden = within(2000);

        REQUIRE_MESSAGE((hidden >= 1 && hidden <= 4), hidden);
        rig.v->setWatched(true);

        const auto hasNewPictures = [&]
        {
            return rig.pictures > 20 + hidden;
        };

        REQUIRE_MESSAGE(rig.waitFor(hasNewPictures), rig.said());
    }

    // The messages for it from somebody who did not ask are no mistake to live with.
    void nothingLighterUnlessAskedFor()
    {
        Rig rig({ 320, 200, 1, 60, true, TestDesktop::Scene::Still, true });

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 0 && rig.welcome;
        };

        REQUIRE_MESSAGE(rig.waitFor(done), rig.said());
        REQUIRE((!rig.welcome->lighter && !rig.welcome->pointerApart && !rig.look));
        UPDRAFT_COMPARE(int(rig.shown.codec), int(Codec::Tiles));

        const int pictures = rig.pictures;

        rig.v->setWatched(false); // says nothing to such a machine
        rig.v->send(InputEvent::move(0, 0.9, 0.9));

        const auto hasNewPicture = [&]
        {
            return rig.pictures > pictures;
        };

        REQUIRE_MESSAGE(rig.waitFor(hasNewPicture),
                        rig.said()); // the pointer is in the picture
        REQUIRE((rig.hostEnded.empty() && rig.pointedAt.empty()));
    }

    void picturesInputAndACleanEnd()
    {
        Rig rig({ 400, 300, 2, 60, true });

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 5 && rig.welcome;
        };

        REQUIRE(rig.waitFor(done));
        UPDRAFT_COMPARE(rig.code, rig.h->code());
        UPDRAFT_COMPARE(rig.seenKey, rig.machine.publicKey);
        UPDRAFT_COMPARE(rig.welcome->displays.size(), std::size_t(2));

        const Image& shown = *rig.shown.image; // smaller when this computer is too busy to keep up

        REQUIRE((shown.width() <= 400 && std::abs(shown.width() * 3 - shown.height() * 4) <= 8));

        rig.v->send(InputEvent::move(0, 0.1, 0.1));

        for (int i = 0; i < 50; ++i)
        {
            rig.v->send(InputEvent::move(0, 0.2, i / 100.0));
        }

        rig.v->send(InputEvent::press(MouseButton::Left, true));
        rig.v->send(InputEvent::press(MouseButton::Left, false));
        rig.v->send(InputEvent::key(0x04, true));

        const auto hasClicked = [&]
        {
            return !rig.desktop.injected().empty() && rig.desktop.injected().back().event.kind == InputEvent::Kind::Key;
        };

        REQUIRE(test::Wait::until(hasClicked));

        const auto in = rig.desktop.injected();

        REQUIRE_MESSAGE(in.size() < 12, in.size()); // the moves were merged; the presses were not

        const auto matches = [](const auto& i)
        {
            return i.event.kind == InputEvent::Kind::Button;
        };

        const auto press = std::ranges::find_if(in, matches);

        REQUIRE(std::abs((press - 1)->event.y - 0.49) < 1e-6); // the press comes after the newest move

        rig.v->select(1);

        const auto isOtherDisplay = [&]
        {
            return rig.welcome->display == 1;
        };

        REQUIRE(rig.waitFor(isOtherDisplay));
        REQUIRE(!rig.desktop.holdsNothing());
        rig.v->end();

        const auto hasEnded = [&]
        {
            return !rig.hostEnded.empty();
        };

        REQUIRE(rig.waitFor(hasEnded));
        UPDRAFT_COMPARE(rig.hostEnded, std::string("ended-by-viewer"));
        REQUIRE(rig.desktop.holdsNothing());
        REQUIRE(!rig.desktop.capturing());
        REQUIRE(!rig.desktop.isOpen());
        UPDRAFT_COMPARE(rig.summary->keys, 1);
        UPDRAFT_COMPARE(rig.summary->clicks, 1);

        const auto isUsedUp = [&]
        {
            return rig.relay->sessions() == 0;
        };

        REQUIRE(test::Wait::until(isUsedUp)); // used up
    }

    void viewSessionRefusesInputWhateverIsSent()
    {
        Rig rig;
        rig.host.scope = Scope::View;

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 0;
        };

        REQUIRE(rig.waitFor(done));
        rig.v->send(InputEvent::press(MouseButton::Left, true));
        rig.v->send(InputEvent::key(0x04, true));
        rig.v->send(InputEvent::type("x"));
        rig.v->playMacro(R"({"name":"m","steps":[{"key":"a"}]})");

        const auto hasNotices = [&]
        {
            return rig.notices.size() >= 2;
        };

        REQUIRE_MESSAGE(rig.waitFor(hasNotices), rig.said());
        UPDRAFT_COMPARE(rig.notices[0], std::string("view-only"));
        UPDRAFT_COMPARE(rig.notices[1], std::string("macros-off"));
        REQUIRE(rig.desktop.injected().empty());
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
            Rig rig;

            if (c.before)
            {
                c.before(rig);
            }

            REQUIRE(rig.startRelay());
            rig.startHost();
            rig.startViewer();

            const auto done = [&]
            {
                return rig.pictures > 0;
            };

            REQUIRE(rig.waitFor(done));
            rig.v->send(InputEvent::key(fleet::Keys::kShift, true));
            rig.v->send(InputEvent::press(MouseButton::Right, true));

            const auto hasTyped = [&]
            {
                return rig.desktop.injected().size() >= 2;
            };

            REQUIRE(test::Wait::until(hasTyped));
            c.cause(rig);

            const auto hasEnded = [&]
            {
                return !rig.hostEnded.empty();
            };

            REQUIRE_MESSAGE(rig.waitFor(hasEnded), c.reason);
            REQUIRE_MESSAGE((rig.hostEnded == c.reason || (!rig.v && rig.hostEnded == "ended-by-viewer")),
                            c.reason << " but " << rig.said());
            REQUIRE_MESSAGE(rig.desktop.holdsNothing(), c.reason);
            REQUIRE(!rig.desktop.capturing());

            if (!rig.v || !rig.relay || std::strcmp(c.reason, "disconnected") == 0)
            {
                continue;
            }

            const auto hasViewerEnded = [&]
            {
                return !rig.viewerEnded.empty();
            };

            REQUIRE(rig.waitFor(hasViewerEnded));
            UPDRAFT_COMPARE(rig.viewerEnded, std::string(c.reason)); // the operator is told why
        }
    }

    // A relay that holds everything back cannot keep a key down.
    void aSilentViewerLosesItsKeysThenTheSession()
    {
        bool silent = false; // before the rig, whose threads look at them to the end
        std::mutex lock;
        Rig rig;
        rig.host.quietRelease = milliseconds(700);
        rig.host.quietEnd = milliseconds(2500);

        REQUIRE(rig.startRelay());
        rig.startHost();

        const auto dropWhenSilent = [&](int, std::string m)
        {
            const std::lock_guard guard(lock);

            return silent ? std::vector<std::string>{} : std::vector<std::string>{ std::move(m) };
        };

        rig.startViewer(std::make_unique<Tamper>(std::make_unique<RelayLink>(rig.link(false)), dropWhenSilent));

        const auto done = [&]
        {
            return rig.pictures > 0;
        };

        REQUIRE(rig.waitFor(done));
        rig.v->send(InputEvent::key(fleet::Keys::kShift, true));

        const auto hasTypedOnce = [&]
        {
            return rig.desktop.injected().size() == 1;
        };

        REQUIRE(test::Wait::until(hasTypedOnce));

        {
            const std::lock_guard guard(lock);

            silent = true;
        }

        const auto holdsNothing = [&]
        {
            return rig.desktop.holdsNothing();
        };

        REQUIRE(test::Wait::until(holdsNothing));
        REQUIRE(rig.hostEnded.empty());

        const auto hasHostEnded = [&]
        {
            return !rig.hostEnded.empty();
        };

        REQUIRE(rig.waitFor(hasHostEnded));
        UPDRAFT_COMPARE(rig.hostEnded, std::string("timeout"));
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
                Rig rig;

                REQUIRE(rig.startRelay());

                auto bent = std::make_unique<Tamper>(std::make_unique<RelayLink>(rig.link(fromHost)), change);

                rig.startHost(fromHost ? std::move(bent) : nullptr);
                rig.startViewer(fromHost ? nullptr : std::move(bent));

                const std::string& ended = fromHost ? rig.viewerEnded : rig.hostEnded;

                const auto done = [&]
                {
                    return !ended.empty();
                };

                REQUIRE_MESSAGE(rig.waitFor(done), what);
                REQUIRE_MESSAGE(ended == "tampered", what << ": " << ended);
            }
        }
    }

    void onlyThisMachineAndThisViewer()
    {
        {
            // another machine's key than the one it was vouched for with
            Rig rig;
            rig.viewer.expectedKey = base::Crypto::generateKeyPair().publicKey;

            REQUIRE(rig.startRelay());
            rig.startHost();
            rig.startViewer();

            const auto done = [&]
            {
                return !rig.viewerEnded.empty();
            };

            REQUIRE(rig.waitFor(done));
            UPDRAFT_COMPARE(rig.viewerEnded, std::string("key-changed"));
            REQUIRE((rig.code.empty() && rig.pictures == 0 && !rig.live));
        }

        {
            // that key itself is welcome
            Rig rig;
            rig.viewer.expectedKey = rig.machine.publicKey;

            REQUIRE(rig.startRelay());
            rig.startHost();
            rig.startViewer();

            const auto done = [&]
            {
                return rig.pictures > 0;
            };

            REQUIRE(rig.waitFor(done));
        }

        {
            // a signature for another machine
            Rig rig;
            rig.viewer.machineId = "x";

            REQUIRE(rig.startRelay());
            rig.startHost();
            rig.machineId = std::string(64, 'b');
            rig.startViewer();

            const auto done = [&]
            {
                return !rig.viewerEnded.empty();
            };

            REQUIRE(rig.waitFor(done));
            UPDRAFT_COMPARE(rig.viewerEnded, std::string("not-the-machine"));
        }

        {
            // someone with the ticket but not the grant's key: it cannot make a single valid message
            Rig rig;

            REQUIRE(rig.startRelay());
            rig.startHost();
            rig.viewer.keys = Handshake::KeyPair::make();

            // the machine's signature names the real viewer, so an impostor must skip that check: speak to the relay
            // directly
            RelayLink impostor(rig.link(false));
            Link::Events events;
            std::string fake;

            events.received = [&](const std::string& m)
            {
                const auto hello = Handshake::decode(m);
                auto keys = hello ? Handshake::viewer(rig.viewer.keys, hello->hostKey, "t") : std::nullopt;
                if (keys)
                {
                    impostor.send(keys->channel.seal(Wire::encode(Messages::Ready
                    {
                        { Codec::Tiles },
                        60
                    })));
                }
            };

            events.closed = [](const std::string&) {};
            impostor.open(std::move(events));

            const auto done = [&]
            {
                return !rig.hostEnded.empty();
            };

            REQUIRE(rig.waitFor(done));
            UPDRAFT_COMPARE(rig.hostEnded, std::string("tampered"));
            REQUIRE(!rig.live);
            REQUIRE(!rig.desktop.capturing());
            impostor.close();
        }
    }

    // The relay (or anyone in the grant's way) answers the first connection itself, with a key of its own. The operator
    // sees a picture and another code than the machine's banner; nothing they do is sent until they say it matches.
    void aRelayPosingAsTheMachineGetsNoInput()
    {
        Rig rig;

        rig.viewer.expectedKey.clear();
        REQUIRE(rig.startRelay());

        const auto posing = base::Crypto::generateKeyPair();
        TestDesktop fake(TestDesktop::Options
        {
            320,
            200,
            1,
            60,
            true
        });

        rig.host.session = rig.session;
        rig.host.viewerKey = rig.viewer.keys.publicKey; // from the signed command, which the relay can read
        rig.host.machineId = rig.machineId;

        HostSession real(rig.desktop, rig.host, {}); // the machine itself, which never gets through
        HostSession impostor(fake, rig.host, {});
        const std::string text =
            fleet::SessionProof::text(rig.session, rig.viewer.keys.publicKey, impostor.publicKey(), rig.machineId);

        impostor.start(
        {
            posing.publicKey,
            updraft::Signature::make(updraft::DocumentKind::Session, text, posing.secretKey)->signature
        },
                       std::make_unique<RelayLink>(rig.link(true)));
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 3;
        };

        REQUIRE(rig.waitFor(done));
        REQUIRE(!rig.known);
        REQUIRE(!rig.v->trusted());
        REQUIRE(rig.code != real.code()); // the two screens differ, and only the operator can say so
        rig.v->control(true);
        rig.v->send(InputEvent::type("secret"));
        rig.v->send(InputEvent::press(MouseButton::Left, true));
        rig.v->playMacro(R"({"name":"m","steps":[{"text":"secret"}]})");
        std::this_thread::sleep_for(milliseconds(400));
        REQUIRE(fake.injected().empty());
        rig.v->confirm();
        rig.v->control(true);
        rig.v->send(InputEvent::key(0x04, true));

        const auto hasTypedOnce = [&]
        {
            return fake.injected().size() == 1;
        };

        REQUIRE(test::Wait::until(hasTypedOnce)); // only what came after
    }

    // A machine that sends pictures faster than they can be decoded, whatever the acknowledgements say.
    void aFloodOfPicturesEndsTheSession()
    {
        const auto keys = Handshake::KeyPair::make();
        const auto hostKeys = Handshake::KeyPair::make();
        const auto machine = base::Crypto::generateKeyPair();
        const std::string text(32, 'a');
        const std::string currentText = fleet::SessionProof::text(text, keys.publicKey, hostKeys.publicKey, "m");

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
        Direct* direct = link.get();
        std::atomic<bool> hold{ true };
        std::string ended;
        std::mutex lock;
        ViewerSession::Options options;
        options.session = text;
        options.machineId = "m";
        options.keys = keys;
        options.codecs = { Codec::Tiles };
        ViewerSession::Events events;

        events.picture = [&](const ViewerSession::Shown&)
        {
            while (hold)
            {
                std::this_thread::sleep_for(milliseconds(2));
            }
        }; // a slow computer

        events.ended = [&](const std::string& r)
        {
            const std::lock_guard guard(lock);

            ended = r;
        };

        ViewerSession session(std::move(link), std::move(options), std::move(events));

        session.start();

        const auto done = [&]
        {
            return direct->open_.load();
        };

        REQUIRE(test::Wait::until(done));

        auto host = Handshake::host(hostKeys, keys.publicKey, currentText);

        direct->e.received(Handshake::encode(
            {
                hostKeys.publicKey, machine.publicKey,
                updraft::Signature::make(updraft::DocumentKind::Session, currentText, machine.secretKey)->signature
            }));

        TilesEncoder enc;
        std::string why;
        const auto encoded = enc.encode({ TestDesktop::pattern(640, 400, 0, 0), {}, {} }, true, &why);

        REQUIRE(encoded->data.size() < Messages::kChunk);

        for (std::uint32_t n = 1; n <= 200; ++n)
        {
            direct->e.received(host->channel.seal(Wire::encode(Messages::Video
            {
                n,
                Codec::Tiles,
                true,
                640,
                400,
                0,
                std::uint32_t(encoded->data.size()),
                0,
                encoded->data
            })));
        }

        hold = false;

        const auto hasEnded = [&]
        {
            const std::lock_guard guard(lock);

            return !ended.empty();
        };

        REQUIRE(test::Wait::until(hasEnded));
        UPDRAFT_COMPARE(ended, std::string("protocol"));
    }

    // A viewer that asks and asks and never reads: the answers do not pile up in the machine.
    void aFloodOfPingsIsNotAnswered()
    {
        // takes everything and passes nothing on
        struct Stuck final : Link
        {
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
        HostSession::Options options;
        options.session = std::string(32, 'a');
        options.viewerKey = keys.publicKey;
        options.machineId = "m";
        options.codecs = { Codec::Tiles };
        HostSession session(desktop, options, {});
        auto link = std::make_unique<Stuck>();
        Stuck* stuck = link.get();

        session.start({ std::string(32, 'k'), std::string(64, 's') }, std::move(link));

        const auto done = [&]
        {
            return stuck->sent == 1;
        };

        REQUIRE(test::Wait::until(done));

        auto viewer =
            Handshake::viewer(keys, session.publicKey(),
                              fleet::SessionProof::text(options.session, keys.publicKey, session.publicKey(), "m"));

        stuck->e.received(viewer->channel.seal(Wire::encode(Messages::Ready
        {
            { Codec::Tiles },
            30
        })));

        for (int i = 0; i < 100000; ++i)
        {
            stuck->e.received(viewer->channel.seal(Wire::encode(Messages::Ping
            {
                1
            })));
        }

        REQUIRE_MESSAGE(stuck->held < 5 * Messages::kChunk + 1024 * 1024, stuck->held.load());
    }

    void aLockStopsPicturesAtOnce()
    {
        Rig rig({ 320, 200, 1, 60, true });
        std::atomic<bool> locked{ false };
        std::atomic<int> after{ 0 };
        std::atomic<std::uint64_t> lockedAt{ 0 };

        rig.onPicture = [&](const ViewerSession::Shown& s)
        {
            if (locked && s.captured > lockedAt)
            {
                ++after;
            }
        };

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 10;
        };

        REQUIRE(rig.waitFor(done));
        rig.desktop.setSession(SessionState::Locked);
        lockedAt = std::uint64_t(
            std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count());
        locked = true;

        const auto hasEnded = [&]
        {
            return !rig.hostEnded.empty();
        };

        REQUIRE(rig.waitFor(hasEnded));
        std::this_thread::sleep_for(milliseconds(100));
        UPDRAFT_COMPARE(after.load(), 0); // nothing that was on the screen after it was locked
        UPDRAFT_COMPARE(rig.hostEnded, std::string("locked"));
    }

    // UAC's prompt: what was held cannot be let go behind it, so it is when the desktop is back. The time still runs.
    void aSystemPromptNeitherKeepsKeysNorTheSession()
    {
        Rig rig;

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 0;
        };

        REQUIRE(rig.waitFor(done));
        rig.v->send(InputEvent::key(fleet::Keys::kShift, true));

        const auto holdsKey = [&]
        {
            return !rig.desktop.holdsNothing();
        };

        REQUIRE(test::Wait::until(holdsKey));
        rig.desktop.refuseReleases(true);
        rig.desktop.setSession(SessionState::Secure);
        std::this_thread::sleep_for(milliseconds(900));
        REQUIRE(!rig.desktop.holdsNothing()); // still pending, not forgotten
        rig.desktop.refuseReleases(false);
        rig.desktop.setSession(SessionState::Active);

        const auto holdsNothing = [&]
        {
            return rig.desktop.holdsNothing();
        };

        REQUIRE(test::Wait::until(holdsNothing));
        REQUIRE(rig.hostEnded.empty());

        Rig shorter;
        shorter.host.longest = milliseconds(1200);

        REQUIRE(shorter.startRelay());
        shorter.startHost();
        shorter.startViewer();

        const auto hasPicture = [&]
        {
            return shorter.pictures > 0;
        };

        REQUIRE_MESSAGE(shorter.waitFor(hasPicture), shorter.said());
        shorter.desktop.setSession(SessionState::Secure);

        const auto hasShorterEnded = [&]
        {
            return !shorter.hostEnded.empty();
        };

        REQUIRE(shorter.waitFor(hasShorterEnded, 5000));
        UPDRAFT_COMPARE(shorter.hostEnded, std::string("expired"));
    }

    void endStopsAMacroAtOnce()
    {
        Rig rig;

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 0;
        };

        REQUIRE(rig.waitFor(done));
        rig.v->playMacro(R"({"name":"m","repeat":1000,"steps":[{"text":"aaaaaaaaaa"}]})");

        const auto hasTyped = [&]
        {
            return rig.desktop.injected().size() > 5;
        };

        REQUIRE(test::Wait::until(hasTyped));
        rig.h->end("ended-here");

        const std::size_t then = rig.desktop.injected().size();

        const auto hasEnded = [&]
        {
            return !rig.hostEnded.empty();
        };

        REQUIRE(rig.waitFor(hasEnded));
        REQUIRE_MESSAGE(rig.desktop.injected().size() <= then + 1,
                        (rig.desktop.injected().size() - then)); // one may have been on its way
    }

    void relayLetsInOneOfEachWithItsTicket()
    {
        Rig rig;
        RelayServer::Options options;
        options.maxSessions = 2;

        REQUIRE(rig.startRelay(options));
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 0;
        };

        REQUIRE(rig.waitFor(done));
        UPDRAFT_COMPARE(tryJoin(rig.link(false)), std::string("taken")); // a second viewer
        UPDRAFT_COMPARE(tryJoin(rig.link(true)), std::string("taken"));

        auto bad = rig.link(false);
        bad.ticket = fleet::RelayTicket::agent("report", rig.session); // the other side's ticket

        UPDRAFT_COMPARE(tryJoin(bad), std::string("refused"));
        bad.ticket = "admin";
        UPDRAFT_COMPARE(tryJoin(bad), std::string("refused"));

        auto unknown = rig.link(false);
        unknown.session = fleet::DesktopGrant::newSession();
        unknown.ticket = fleet::RelayTicket::viewer("admin", unknown.session);

        UPDRAFT_COMPARE(tryJoin(unknown), std::string("refused")); // no signed command brought this session

        const auto later = base::Time::now() + std::chrono::minutes(1);

        REQUIRE(rig.relay->allow(unknown.session, later));
        REQUIRE(!rig.relay->allow(fleet::DesktopGrant::newSession(), later)); // the limit
        REQUIRE(!rig.relay->allow("nonsense", later));
        rig.v->end();

        const auto hasEnded = [&]
        {
            return !rig.hostEnded.empty();
        };

        REQUIRE(rig.waitFor(hasEnded));

        auto again = rig.link(false);

        const auto hasOneSession = [&]
        {
            return rig.relay->sessions() == 1;
        };

        REQUIRE(test::Wait::until(hasOneSession));
        UPDRAFT_COMPARE(tryJoin(again), std::string("refused")); // a session is used once
    }

    // One side sends far more than the other takes: the relay stops reading, and goes on from inside its own writes.
    // Every message still arrives, whole and in order.
    void relayHoldsBackAndGoesOn()
    {
        Rig rig;
        RelayServer::Options options;
        options.maxQueued = 300 * 1024;

        REQUIRE(rig.startRelay(options));

        constexpr int kMessages = 300;

        const auto message = [](int n)
        {
            return std::to_string(n) + ":" + std::string(std::size_t(100 + (n * 7919) % 200000), char('a' + n % 26));
        };

        std::mutex lock;
        std::condition_variable changed;
        int got = 0;
        bool wrong = false;
        bool closed = false;
        RelayLink from(rig.link(true));
        RelayLink to(rig.link(false));
        Link::Events in;
        Link::Events out;

        in.received = [&](const std::string& m)
        {
            if (got % 10 == 0)
            {
                std::this_thread::sleep_for(milliseconds(20)); // a slow reader: the relay's writes have to wait
            }

            const std::lock_guard guard(lock);

            wrong = wrong || m != message(got);
            ++got;
            changed.notify_all();
        };

        in.closed = out.closed = [&](const std::string&)
        {
            const std::lock_guard guard(lock);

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
            std::unique_lock guard(lock);

            const auto hasAll = [&]
            {
                return got == kMessages || closed;
            };

            changed.wait_for(guard, std::chrono::seconds(20), hasAll);
            UPDRAFT_COMPARE(got, kMessages);
            REQUIRE(!wrong);
        }

        from.close();
        to.close();
    }

    // A link's own thread answers while another one sends: what goes out is in the order of the calls, as sealed
    // records need.
    void messagesOfTwoThreadsKeepTheirOrder()
    {
        Rig rig;

        REQUIRE(rig.startRelay());

        constexpr int kMessages = 2000;
        std::mutex sending;
        std::mutex lock;
        std::condition_variable changed;
        int next = 0;
        int got = 0;
        bool wrong = false;
        bool closed = false;
        RelayLink one(rig.link(true));
        RelayLink other(rig.link(false));

        const auto sendNext = [&]
        {
            const std::lock_guard guard(sending);

            if (next < kMessages)
            {
                one.send(std::to_string(next++));
            }
        };

        Link::Events mine;
        Link::Events theirs;

        mine.received = [&](const std::string&)
        {
            sendNext();
            std::this_thread::sleep_for(milliseconds(1)); // still busy while the other thread sends
        };

        theirs.received = [&](const std::string& m)
        {
            other.send("answer");

            const std::lock_guard guard(lock);

            wrong = wrong || m != std::to_string(got);

            if (++got == kMessages)
            {
                changed.notify_all();
            }
        };

        mine.closed = theirs.closed = [&](const std::string&)
        {
            const std::lock_guard guard(lock);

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
            std::unique_lock guard(lock);

            const auto hasAll = [&]
            {
                return got == kMessages || closed;
            };

            changed.wait_for(guard, std::chrono::seconds(20), hasAll);
            UPDRAFT_COMPARE(got, kMessages);
            REQUIRE(!wrong);
        }

        one.close();
        other.close();
    }

    void relayClosesAtTheEndOfTheGrant()
    {
        Rig rig;

        REQUIRE(rig.startRelay());
        rig.session = fleet::DesktopGrant::newSession();
        REQUIRE(rig.relay->allow(rig.session, base::Time::now() + milliseconds(1500)));
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 0;
        };

        REQUIRE(rig.waitFor(done));

        const auto haveBothEnded = [&]
        {
            return !rig.hostEnded.empty() && !rig.viewerEnded.empty();
        };

        REQUIRE(rig.waitFor(haveBothEnded));
        UPDRAFT_COMPARE(rig.hostEnded, std::string("disconnected"));
        UPDRAFT_COMPARE(rig.relay->sessions(), std::size_t(1)); // the one startRelay() allowed, never joined
    }

    void relayWantsTlsOffThisMachine()
    {
        std::string err;
        RelayServer::Options options;
        options.bindAddress = "0.0.0.0";
        Rig rig;

        REQUIRE(!rig.startRelay(options, &err));
        REQUIRE_MESSAGE(err.find("without TLS") != std::string::npos, err);

        RelayServer::Options none;

        REQUIRE(!RelayServer(none).start(&err));
        REQUIRE(err.find("key") != std::string::npos);
    }

    void overTls()
    {
        test::TempDir dir;
        RelayServer::Options options;
        options.tlsCert = dir.filePath("c.pem");
        options.tlsKey = dir.filePath("k.pem");
        std::string err;

        REQUIRE_MESSAGE(tls::OpenSsl::writeSelfSigned(options.tlsCert, options.tlsKey, &err), err);

        Rig rig;

        REQUIRE_MESSAGE(rig.startRelay(options, &err), err);

        const auto trusting = [&](bool agent)
        {
            auto link = rig.link(agent);
            link.caFile = options.tlsCert;

            return std::make_unique<RelayLink>(link);
        };

        UPDRAFT_COMPARE(tryJoin(rig.link(false)), std::string("tls")); // the system does not trust this certificate
        rig.startHost(trusting(true));
        rig.startViewer(trusting(false));

        const auto done = [&]
        {
            return rig.pictures > 3;
        };

        REQUIRE(rig.waitFor(done));
    }

    // Whatever arrives at the relay's port, it answers or hangs up, and serves the next one.
    void relaySurvivesGarbage()
    {
        Rig rig;

        REQUIRE(rig.startRelay());

        test::Random rng(0xDE5C);
        const std::string seed =
            "GET /v1/desk/" + rig.session +
            "/viewer HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\nAuthorization: Bearer " +
            fleet::RelayTicket::viewer("admin", rig.session) + "\r\n\r\n\x82\x85\x01\x02\x03\x04hello";
        for (int i = 0; i < 150; ++i)
        {
            std::string text = seed;

            for (int k = 0; k < 3; ++k)
            {
                text[rng.bounded(std::uint32_t(text.size()))] = char(rng.bounded(256u));
            }

            std::string err;
            const auto fd = test::Net::connect("127.0.0.1", rig.relay->port(), &err);

            REQUIRE_MESSAGE(fd != test::Net::invalid, err);
            test::Net::send(fd, text.data(), text.size());
            test::Net::close(fd);
        }

        // a mutated request may have taken the viewer's place until its socket is gone
        const auto done = [&]
        {
            return tryJoin(rig.link(false)) == "opened";
        };

        REQUIRE(test::Wait::until(done));
        rig.startHost();
        rig.startViewer();

        const auto hasPictureOrEnded = [&]
        {
            return rig.pictures > 0 || !rig.viewerEnded.empty();
        };

        REQUIRE(rig.waitFor(hasPictureOrEnded));
        REQUIRE_MESSAGE(rig.pictures > 0, rig.viewerEnded);
    }

    void macrosPlayInASession()
    {
        Rig rig;

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 0 && rig.welcome;
        };

        REQUIRE(rig.waitFor(done));
        REQUIRE(rig.welcome->macros);
        rig.v->playMacro(R"({"name":"m","steps":[{"jump":1}]})");

        const auto hasNotice = [&]
        {
            return rig.notices.size() == 1;
        };

        REQUIRE(rig.waitFor(hasNotice));
        UPDRAFT_COMPARE(rig.notices[0], std::string("macro-invalid"));
        rig.v->playMacro(R"({"name":"m","steps":[{"move":[0.5,0.5]},{"text":"hi"},{"key":"enter"}]})");

        const auto hasMacroEnded = [&]
        {
            return !rig.macros.empty() && !rig.macros.back().running;
        };

        REQUIRE(rig.waitFor(hasMacroEnded));
        UPDRAFT_COMPARE(rig.macros.back().reason, std::string("done"));
        UPDRAFT_COMPARE(rig.macros.back().steps, 3u);
        rig.v->playMacro(R"({"name":"m","steps":[{"press":"shift"},{"wait":60000},{"release":"shift"}]})");

        const auto holdsKey = [&]
        {
            return !rig.desktop.holdsNothing();
        };

        REQUIRE(test::Wait::until(holdsKey));
        rig.v->stopMacro();

        const auto hasViewerStopped = [&]
        {
            return !rig.macros.back().running && rig.macros.back().reason == "ended-by-viewer";
        };

        REQUIRE(rig.waitFor(hasViewerStopped));
        REQUIRE(rig.desktop.holdsNothing());
    }

    void notAllowedByTheSystem()
    {
        Rig rig;
        Permissions permissions;
        permissions.control = "no";

        rig.desktop.setPermissions(permissions);
        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 0 && rig.welcome;
        };

        REQUIRE_MESSAGE(rig.waitFor(done), rig.said()); // it can still be seen
        REQUIRE(rig.welcome->scope == Scope::View);
        UPDRAFT_COMPARE(rig.welcome->whyNot, std::string("no-permission"));
    }

    // Control begins when it is taken and ends when it is given back, as often as they like, on every way through the
    // relay.
    void controlIsTakenAndGivenBack()
    {
        for (const live::Transport via : test::RelayVia::of(false))
        {
            Rig rig;
            rig.viewerVia = { via };
            rig.takes = false;
            rig.host.hold = true;

            REQUIRE(rig.startRelay());
            rig.startHost();
            rig.startViewer();

            const auto done = [&]
            {
                return rig.pictures > 0 && rig.welcome;
            };

            REQUIRE_MESSAGE(rig.waitFor(done), rig.said());
            REQUIRE((rig.welcome->scope == Scope::Control && rig.welcome->whyNot.empty()));
            rig.v->send(InputEvent::key(0x04, true));
            rig.v->playMacro(R"({"name":"m","steps":[{"key":"a"}]})");

            const auto toldTwice = [&]
            {
                return rig.notices.size() == 2;
            };

            REQUIRE_MESSAGE(rig.waitFor(toldTwice), rig.said());
            UPDRAFT_COMPARE(rig.notices, (std::vector<std::string>{ "view-only", "view-only" }));
            REQUIRE((rig.desktop.injected().empty() && rig.desktop.useLocally()));

            for (std::size_t turn = 0; turn < 2; ++turn)
            {
                rig.v->control(true);

                const auto taken = [&]
                {
                    return rig.controlled.size() == 2 * turn + 1 && rig.controlledThere == rig.controlled &&
                           !rig.heldThere.empty() && rig.heldThere.back() == LocalInput::Held;
                };

                REQUIRE_MESSAGE(rig.waitFor(taken), rig.said());
                REQUIRE((rig.controlled.back() && !rig.desktop.useLocally()));
                rig.v->send(InputEvent::key(0xE1, true));
                rig.v->send(InputEvent::press(MouseButton::Left, true));

                const auto holds = [&]
                {
                    return !rig.desktop.holdsNothing();
                };

                REQUIRE(test::Wait::until(holds));
                rig.v->playMacro(R"({"name":"m","steps":[{"press":"ctrl"},{"wait":60000},{"release":"ctrl"}]})");

                const auto plays = [&]
                {
                    return rig.macros.size() > turn && rig.macros.back().running;
                };

                REQUIRE_MESSAGE(rig.waitFor(plays), rig.said());
                rig.v->control(false);

                const auto given = [&]
                {
                    return rig.controlled.size() == 2 * turn + 2 && rig.controlledThere == rig.controlled &&
                           rig.heldThere.back() == LocalInput::Free && !rig.macros.back().running;
                };

                REQUIRE_MESSAGE(rig.waitFor(given), rig.said());
                REQUIRE((!rig.controlled.back() && rig.desktop.holdsNothing() && rig.desktop.useLocally()));

                const std::size_t before = rig.desktop.injected().size();

                rig.v->send(InputEvent::key(0x04, true));
                std::this_thread::sleep_for(milliseconds(150));
                UPDRAFT_COMPARE(rig.desktop.injected().size(), before);
            }

            REQUIRE((rig.hostEnded.empty() && rig.viewerEnded.empty())); // the session goes on
        }
    }

    // A viewer of another make, where the person there allowed only seeing.
    void onlySeeingCannotBeGotRound()
    {
        Rig rig;
        rig.takes = false;
        rig.host.scope = Scope::View;
        rig.host.whyNotControl = "only-see";
        rig.host.hold = true;

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 0 && rig.welcome;
        };

        REQUIRE_MESSAGE(rig.waitFor(done), rig.said());
        UPDRAFT_COMPARE(rig.welcome->whyNot, std::string("only-see"));

        for (int i = 0; i < 3; ++i)
        {
            rig.v->control(true);
            rig.v->holdLocal(true);
            rig.v->send(InputEvent::press(MouseButton::Left, true));
            rig.v->playMacro(R"({"name":"m","steps":[{"key":"a"}]})");
        }

        const auto answered = [&]
        {
            return rig.controlled.size() == 3 && !rig.notices.empty();
        };

        REQUIRE_MESSAGE(rig.waitFor(answered), rig.said());
        std::this_thread::sleep_for(milliseconds(300));

        const std::lock_guard guard(rig.lock);

        REQUIRE(std::ranges::count(rig.controlled, true) == 0);
        REQUIRE((rig.controlledThere.empty() && rig.heldThere.empty() && rig.macros.empty()));
        REQUIRE((rig.desktop.injected().empty() && rig.desktop.useLocally()));
    }

    // Two people at one mouse: the one there waits, from the moment the other takes control until the session is over.
    void theirOwnInputWaitsWhileSomebodyControls()
    {
        Rig rig;
        rig.host.hold = true;
        rig.takes = false;

        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.pictures > 1 && rig.welcome;
        };

        REQUIRE_MESSAGE(rig.waitFor(done), rig.said());
        std::this_thread::sleep_for(milliseconds(900));
        REQUIRE((rig.desktop.useLocally() && rig.held.empty())); // only looked at so far

        const auto last = [&]
        {
            const std::lock_guard guard(rig.lock);

            return rig.held.empty()                      ? std::string("none")
                   : rig.held.back() == LocalInput::Held ? "held"
                   : rig.held.back() == LocalInput::Free ? "free"
                                                         : "cannot";
        };

        rig.v->control(true);

        const auto isHeld = [&]
        {
            return last() == "held";
        };

        REQUIRE(test::Wait::until(isHeld));
        REQUIRE(
            (!rig.desktop.useLocally() && !rig.desktop.pressLocally(4, true) && !rig.desktop.pressLocally(4, false)));
        rig.v->playMacro(R"({"name":"m","steps":[{"wait":900},{"key":"a"}]})"); // nothing of theirs pauses it

        const auto hasMacro = [&]
        {
            return !rig.macros.empty();
        };

        REQUIRE_MESSAGE(rig.waitFor(hasMacro), rig.said());
        REQUIRE(!rig.desktop.useLocally());

        const auto hasMacroEnded = [&]
        {
            return !rig.macros.back().running;
        };

        REQUIRE_MESSAGE(rig.waitFor(hasMacroEnded), rig.said());

        const auto matches = [](const auto& m)
        {
            return m.paused;
        };

        REQUIRE(std::ranges::none_of(rig.macros, matches));
        rig.v->holdLocal(false); // for a password

        const auto isFree = [&]
        {
            return last() == "free";
        };

        REQUIRE(test::Wait::until(isFree));
        REQUIRE(rig.desktop.useLocally());
        rig.v->holdLocal(true);

        const auto isHeldAgain = [&]
        {
            return last() == "held";
        };

        REQUIRE(test::Wait::until(isHeldAgain));

        for (int i = 0; i < 3; ++i)
        {
            for (const bool down : { true, false })
            {
                rig.desktop.pressLocally(0x29, down);
            }
        }

        REQUIRE(rig.desktop.useLocally());

        const auto haveBothEnded = [&]
        {
            return rig.hostEnded == "ended-here" && rig.viewerEnded == "ended-here";
        };

        REQUIRE_MESSAGE(rig.waitFor(haveBothEnded), rig.said());
        REQUIRE((rig.heldThere.size() == 3 && rig.heldThere[0] == LocalInput::Held &&
                 rig.heldThere[1] == LocalInput::Free && rig.heldThere[2] == LocalInput::Held));
    }

    // Whoever controls it is gone: the person there gets their mouse back before the session ends. And where it is off
    // or can't be done.
    void theirInputComesBackWithoutTheViewer()
    {
        {
            Rig rig;
            rig.host.hold = true;
            rig.host.quietRelease = milliseconds(700);
            rig.host.quietEnd = std::chrono::seconds(30);

            REQUIRE(rig.startRelay());
            rig.startHost();

            std::atomic<bool> gone{ false };

            const auto dropWhenGone = [&gone](int, std::string m)
            {
                return gone ? std::vector<std::string>{} : std::vector<std::string>{ std::move(m) };
            };

            rig.startViewer(std::make_unique<Tamper>(std::make_unique<RelayLink>(rig.link(false)), dropWhenGone));

            const auto done = [&]
            {
                return rig.welcome.has_value();
            };

            REQUIRE_MESSAGE(rig.waitFor(done), rig.said());
            rig.v->send(InputEvent::press(MouseButton::Left, true));

            const auto isHeldThere = [&]
            {
                return !rig.heldThere.empty() && rig.heldThere.back() == LocalInput::Held;
            };

            REQUIRE(rig.waitFor(isHeldThere));
            gone = true;

            const auto isFreeThere = [&]
            {
                return rig.heldThere.back() == LocalInput::Free;
            };

            REQUIRE(rig.waitFor(isFreeThere));
            REQUIRE((rig.desktop.useLocally() && rig.desktop.holdsNothing() && rig.hostEnded.empty()));
            rig.v.reset();
        }

        for (const bool off : { true, false })
        {
            Rig rig;
            rig.host.hold = !off;

            rig.desktop.cannotHold();
            REQUIRE(rig.startRelay());
            rig.startHost();
            rig.startViewer();

            const auto done = [&]
            {
                return rig.welcome.has_value();
            };

            REQUIRE_MESSAGE(rig.waitFor(done), rig.said());
            rig.v->send(InputEvent::move(0, 0.5, 0.5));
            std::this_thread::sleep_for(milliseconds(1200));
            REQUIRE(rig.desktop.useLocally());

            const std::lock_guard guard(rig.lock);

            REQUIRE((off ? rig.held.empty() : rig.held == std::vector<LocalInput>{ LocalInput::Cannot }));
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
UPDRAFT_CASE(TstDeskSession, controlIsTakenAndGivenBack)
UPDRAFT_CASE(TstDeskSession, onlySeeingCannotBeGotRound)
UPDRAFT_CASE(TstDeskSession, theirOwnInputWaitsWhileSomebodyControls)
UPDRAFT_CASE(TstDeskSession, theirInputComesBackWithoutTheViewer)
