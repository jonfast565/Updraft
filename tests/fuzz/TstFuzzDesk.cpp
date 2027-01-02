// Mutation fuzzing of everything screen sharing reads from outside: macros, grants, session messages, picture packets,
// the handshake's first message and the relay's addresses. Fixed seeds; nothing may crash, hang or half-accept.
#include "FuzzSupport.h"
#include "support/Random.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/desk/AnnexB.h"
#include "updraft/desk/Channel.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/KeptTilesDecoder.h"
#include "updraft/desk/KeptTilesEncoder.h"
#include "updraft/desk/MacroTimeline.h"
#include "updraft/desk/Messages.h"
#include "updraft/desk/Packet.h"
#include "updraft/desk/RunTiles.h"
#include "updraft/desk/RunTilesDecoder.h"
#include "updraft/desk/TestDesktop.h"
#include "updraft/desk/TilesDecoder.h"
#include "updraft/desk/TilesEncoder.h"
#include "updraft/desk/Wire.h"
#include "updraft/desk_relay/RelayPath.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/live/Parcel.h"

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::desk;

class TstFuzzDesk
{
public:
    // A macro is refused with a reason, or it is one the player can run: balanced, in range, within its limits.
    void macrosAreRefusedOrSafe()
    {
        test::Random rng(0x3AC0);
        const std::string seed =
            R"({"name":"m","display":0,"repeat":2,"steps":[{"move":[0.5,0.42],"ms":200},{"click":"left","count":2},{"wait":500},{"key":"ctrl+shift+p"},{"text":"licence"},{"press":"shift"},{"scroll":[0,-3]},{"release":"shift"},{"drag":[[0.2,0.2],[0.6,0.6]],"ms":400}]})";
        int good = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            std::string why;
            const auto macro = fleet::Macro::parse(mutate(rng, seed), &why);

            if (!macro)
            {
                REQUIRE(!why.empty());
                continue;
            }

            ++good;
            REQUIRE(macro->durationMs() <= fleet::Macro::kMaxMs);

            HeldInput held;

            for (const auto& e : MacroTimeline::expand(*macro))
            {
                held.note(e.event);
                REQUIRE((e.event.x >= 0 && e.event.x <= 1 && e.event.y >= 0 && e.event.y <= 1));
            }

            REQUIRE(held.empty());
            REQUIRE_MESSAGE(fleet::Macro::parse(fleet::Macro::pretty(*macro), &why), why);
        }

        REQUIRE(good > 0);
    }

    void desktopCommandsParseWholeOrNot()
    {
        test::Random rng(0xDE5D);
        const std::string seed =
            R"({"v":1,"id":"cmd-1","serial":5,"issued":"2026-12-01T10:00:00Z","expires":"2026-12-02T10:00:00Z","action":"desktop","account":"alex",
            "desktop":{"session":"0123456789abcdef0123456789abcdef","scope":"control","minutes":30,"key":"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAE=","relay":"wss://f.example:8445"},
            "machines":["aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"]})";
        std::string why;

        REQUIRE_MESSAGE(fleet::CommandCodec::decode(seed, &why), why);

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(mutate(rng, seed), &why);

            if (!decoded || decoded->action != fleet::CommandAction::Desktop)
            {
                continue;
            }

            REQUIRE((decoded->machines.size() == 1 && !decoded->allMachines));
            REQUIRE((fleet::DesktopGrant::validSession(decoded->desktop.session) &&
                     fleet::DesktopGrant::validRelay(decoded->desktop.relay)));
            REQUIRE((decoded->desktop.minutes >= 1 && decoded->desktop.minutes <= 480));
        }
    }

    // What decodes also encodes to the same bytes: there is one way to write each message.
    // What an old client's open line carries: whole with one spelling, or refused.
    void packedParcelsAreWholeOrRefused()
    {
        test::Random rng(0x9A2C);
        live::Parcel parcel;
        parcel.from = 7;
        parcel.ack = 3;
        parcel.messages = { "a", std::string(300, 'x'), "" };
        parcel.over = "ended";

        const std::string seed = parcel.pack();
        int taken = 0;

        REQUIRE(live::Parcel::unpack(seed));

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string bytes = mutate(rng, seed);
            const auto read = live::Parcel::unpack(bytes);

            if (!read)
            {
                continue;
            }

            ++taken;
            REQUIRE(read->messages.size() <= live::Parcel::kMaxMessages);
            REQUIRE(read->pack() == bytes);
        }

        REQUIRE(taken > 0);
    }

    void messagesHaveOneSpelling()
    {
        test::Random rng(0x317E);
        using M = Messages;

        const std::vector<Wire::Any> seeds
        {
            M::Ready
            {
                { Codec::H264, Codec::Tiles },
                60
            },
            InputEvent::move(0, 0.5, 0.5),
            InputEvent::key(4, true),
            InputEvent::type("héllo"),
            InputEvent::scroll(1, -1),
            M::PlayMacro
            {
                R"({"name":"m"})"
            },
            M::Welcome
            {
                Scope::Control,
                true,
                60,
                0,
                "test",
                { { "One", 1920, 1080, true } }
            },
            M::Video
            {
                1,
                Codec::Tiles,
                true,
                640,
                480,
                5,
                8,
                0,
                "12345678"
            },
            M::MacroState
            {
                true,
                false,
                1,
                2,
                "x"
            },
            M::Bye
            {
                "done"
            },
            M::Ping
            {
                1
            },
            M::Ack
            {
                1
            },
            M::Ready
            {
                { Codec::Tiles, Codec::KeptTiles },
                60,
                true
            },
            M::Welcome
            {
                Scope::View,
                false,
                60,
                0,
                "test",
                { { "One", 1920, 1080, true } },
                true,
                true,
                "only-see"
            },
            M::Control
            {
                true
            },
            M::Controlled
            {
                true
            },
            M::SoundWish
            {
                SoundLine::Room,
                true,
                "mic"
            },
            M::SoundOffer
            {
                { "", "mic-off", "no-device" },
                { { "a", "Speakers", true } },
                { { "b", "Headset", false } }
            },
            M::SoundState
            {
                SoundLine::Voice,
                SoundStep::On,
                "x"
            },
            M::Sound
            {
                SoundLine::Machine,
                7,
                "12345678"
            },
            M::Moves
            {
                0,
                7,
                { { 300, -20 }, { 0, 5 }, { -65535, 65535 } }
            },
            M::Moves
            {
                1,
                0,
                { { 1, 1 } }
            },
            M::Pace
            {
                1
            },
            M::PointerLook
            {
                12,
                19,
                1,
                2,
                "123"
            },
            M::PointerAt
            {
                true,
                0.25,
                1
            },
            M::Hold
            {
                true
            },
            M::Held
            {
                LocalInput::Cannot
            }
        };

        for (const Wire::Any& seed : seeds)
        {
            const std::string bytes = Wire::encode(seed);
            for (int i = 0; i < 1000; ++i)
            {
                const std::string text = mutate(rng, bytes);
                const auto back = Wire::decode(text);
                if (back)
                {
                    UPDRAFT_COMPARE(Wire::encode(*back), text);
                }
            }
        }
    }

    void picturePacketsDecodeOrAreRefused()
    {
        test::Random rng(0x711E5);
        TilesEncoder enc;
        std::string err;
        const auto encoded = enc.encode({ TestDesktop::pattern(300, 200, 0, 0), {}, {} }, true, &err);
        const auto next = enc.encode({ TestDesktop::pattern(300, 200, 1, 0), {}, {} }, false, &err);
        TilesDecoder dec;

        REQUIRE(dec.decode(*encoded, &err));

        for (int i = 0; i < kBinaryIters * 4; ++i)
        {
            Packet bad = i % 2 ? *encoded : *next;
            bad.data = mutate(rng, bad.data);

            if (rng.bounded(4u) == 0)
            {
                bad.width = int(rng.bounded(400u));
            }

            err.clear();

            const ImagePtr image = dec.decode(bad, &err);
            if (!image)
            {
                REQUIRE(!err.empty());
            }
            else
            {
                UPDRAFT_COMPARE(image->width(), bad.width);
            }
        }
    }

    void keptTilesDecodeOrAreRefused()
    {
        test::Random rng(0x5E1F);
        KeptTilesEncoder enc;
        KeptTilesDecoder dec;
        std::string err;
        std::vector<Packet> good;

        const auto start = Clock::now();
        for (int i = 0; i < 6; ++i)
        {
            // two windows in turn, so that packets of every kind come
            const auto encoded = enc.encode(
                { TestDesktop::pattern(400, 300, i % 2 * 5, 0), {}, start + std::chrono::seconds(i) }, i == 0, &err);

            REQUIRE((encoded && dec.decode(*encoded, &err)));
            good.push_back(*encoded);
        }

        for (int i = 0; i < kBinaryIters * 4; ++i)
        {
            Packet bad = good[std::size_t(i) % good.size()];
            bad.data = mutate(rng, bad.data);

            if (rng.bounded(4u) == 0)
            {
                bad.width = int(rng.bounded(500u));
            }

            err.clear();

            const ImagePtr image = dec.decode(bad, &err);
            if (!image)
            {
                REQUIRE(!err.empty());
            }
            else
            {
                UPDRAFT_COMPARE(image->width(), bad.width);
            }
        }
    }

    void runTilesDecodeOrAreRefused()
    {
        test::Random rng(0x9A17);
        RunTiles tiles;
        std::string err;
        std::string whole;
        std::string some;

        std::vector<std::uint32_t> pixels(RunTiles::kPixels);
        for (std::uint32_t i = 0; i < 4; ++i)
        {
            // 100 x 70: two by two
            const int w = i % 2 ? 36 : 64;
            const int h = i / 2 ? 6 : 64;

            for (std::size_t k = 0; k < pixels.size(); ++k)
            {
                pixels[k] = rng.bounded(i == 0 ? 0xFFFFFFu : 3u * i) / (1 + std::uint32_t(k % 5));
            }

            tiles.add(&whole, i, pixels.data(), w, h);

            if (i > 1)
            {
                tiles.add(&some, i, pixels.data(), w, h);
            }
        }

        const Packet key
        {
            Codec::RunTiles,
            true,
            100,
            70,
            whole
        };

        const Packet next
        {
            Codec::RunTiles,
            false,
            100,
            70,
            some
        };

        RunTilesDecoder dec;

        REQUIRE(dec.decode(key, &err));

        for (int i = 0; i < kBinaryIters * 10; ++i)
        {
            Packet bad = i % 2 ? key : next;
            bad.data = mutate(rng, bad.data);

            if (rng.bounded(4u) == 0)
            {
                bad.width = int(rng.bounded(400u));
            }

            err.clear();

            const ImagePtr image = dec.decode(bad, &err);
            if (!image)
            {
                REQUIRE(!err.empty());
            }
            else
            {
                UPDRAFT_COMPARE(image->width(), bad.width);
            }
        }
    }

    void systemDecoderSurvivesDamage()
    {
        const auto enc = Codecs::encoder(Codec::H264);

        if (!enc)
        {
            UPDRAFT_SKIP("this platform offers no H.264 here");
        }

        test::Random rng(0x264);
        std::string err;
        const auto encoded = enc->encode({ TestDesktop::pattern(320, 240, 0, 0), {}, {} }, true, &err);

        REQUIRE_MESSAGE(encoded, err);

        const auto dec = Codecs::decoder(Codec::H264);
        for (int i = 0; i < 120; ++i)
        {
            Packet bad = *encoded;
            bad.data = mutate(rng, bad.data);

            dec->decode(bad, &err);
        }

        for (int i = 0; i < kTextIters; ++i)
        {
            for (const std::string_view u : AnnexB::units(mutate(rng, encoded->data.substr(0, 200))))
            {
                REQUIRE(!u.empty());
            }
        }
    }

    void helloAndRelayAddresses()
    {
        test::Random rng(0x4E110);
        const std::string hello =
            Handshake::encode({ std::string(32, 'h'), std::string(32, 'm'), std::string(64, 's') });
        const std::string path = "/x/v1/desk/0123456789abcdef0123456789abcdef/agent";

        REQUIRE(desk_relay::RelayPath::parse(path)->agent);

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string text = mutate(rng, hello);
            if (const auto handshake = Handshake::decode(text))
            {
                UPDRAFT_COMPARE(Handshake::encode(*handshake), text);
            }

            if (const auto parsedPath = desk_relay::RelayPath::parse(mutate(rng, path)))
            {
                REQUIRE(fleet::DesktopGrant::validSession(parsedPath->session));
            }
        }

        auto pair = Handshake::KeyPair::make();
        auto otherPair = Handshake::KeyPair::make();
        auto host = Handshake::host(pair, otherPair.publicKey, "t");
        auto viewer = Handshake::viewer(otherPair, pair.publicKey, "t");
        const std::string record = host->channel.seal("a sealed message");

        for (int i = 0; i < kTextIters; ++i)
        {
            if (const std::string text = mutate(rng, record); text != record)
            {
                REQUIRE(!viewer->channel.open(text));
            }
        }

        REQUIRE(viewer->channel.open(record));
    }
};

UPDRAFT_CASE(TstFuzzDesk, packedParcelsAreWholeOrRefused)
UPDRAFT_CASE(TstFuzzDesk, macrosAreRefusedOrSafe)
UPDRAFT_CASE(TstFuzzDesk, desktopCommandsParseWholeOrNot)
UPDRAFT_CASE(TstFuzzDesk, messagesHaveOneSpelling)
UPDRAFT_CASE(TstFuzzDesk, picturePacketsDecodeOrAreRefused)
UPDRAFT_CASE(TstFuzzDesk, runTilesDecodeOrAreRefused)
UPDRAFT_CASE(TstFuzzDesk, keptTilesDecodeOrAreRefused)
UPDRAFT_CASE(TstFuzzDesk, systemDecoderSurvivesDamage)
UPDRAFT_CASE(TstFuzzDesk, helloAndRelayAddresses)
