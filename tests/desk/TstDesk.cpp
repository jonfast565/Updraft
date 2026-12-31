// The parts of a screen-sharing session that need no network and no screen: the sealed channel, messages, tiles, key
// numbers, pacing, and macros played into and recorded from the test desktop.
#include "../../libs/desk/src/BitWriter.h"
#include "../../libs/desk/src/H264Headers.h"
#include "../../libs/desk/src/HotSpot.h"
#include "../../libs/desk/src/PointerTeller.h"
#include "Pair.h"
#include "support/Random.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/desk/AnnexB.h"
#include "updraft/desk/Channel.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/KeptTilesDecoder.h"
#include "updraft/desk/KeptTilesEncoder.h"
#include "updraft/desk/KeyMap.h"
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/MacroPlayer.h"
#include "updraft/desk/MacroRecorder.h"
#include "updraft/desk/MacroRun.h"
#include "updraft/desk/MacroTimeline.h"
#include "updraft/desk/Messages.h"
#include "updraft/desk/Pacer.h"
#include "updraft/desk/Packet.h"
#include "updraft/desk/PointerPack.h"
#include "updraft/desk/RunTiles.h"
#include "updraft/desk/RunTilesDecoder.h"
#include "updraft/desk/TestDesktop.h"
#include "updraft/desk/TilesDecoder.h"
#include "updraft/desk/TilesEncoder.h"
#include "updraft/desk/Trail.h"
#include "updraft/desk/TypingPace.h"
#include "updraft/desk/WheelNotches.h"
#include "updraft/desk/Wire.h"
#include "updraft/fleet/Keys.h"

#include <algorithm>
#include <cstring>
#include <future>
#include <set>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::desk;
using std::chrono::milliseconds;
using Kind = InputEvent::Kind;

namespace
{

bool samePixels(const Image& a, const Image& b)
{
    if (a.width() != b.width() || a.height() != b.height())
    {
        return false;
    }

    for (int y = 0; y < a.height(); ++y)
    {
        if (std::memcmp(a.pixels() + y * a.stride(), b.pixels() + y * b.stride(), std::size_t(a.width()) * 4) != 0)
        {
            return false;
        }
    }

    return true;
}

Frame frameOf(ImagePtr image, std::vector<Rect> dirty = {})
{
    return { std::move(image), std::move(dirty), Clock::now() };
}

fleet::Macro macro(const std::string& steps, const std::string& head = {})
{
    std::string why;
    auto macro = fleet::Macro::parse(R"({"name":"m",)" + head + R"("steps":)" + steps + "}", &why);

    REQUIRE_MESSAGE(macro, why);
    return *macro;
}

std::string recorded(MacroRecorder& r)
{
    return fleet::Macro::toJson(*r.finish("r"))["steps"].dump();
}

}

class TstDesk
{
public:
    void bothSidesAgreeAndShowTheSameCode()
    {
        Pair pair;

        UPDRAFT_COMPARE(pair.host.code, pair.viewer.code);
        UPDRAFT_COMPARE(pair.host.code.size(), std::size_t(6));
        UPDRAFT_COMPARE(*pair.viewer.channel.open(pair.host.channel.seal("one")), std::string("one"));
        UPDRAFT_COMPARE(*pair.viewer.channel.open(pair.host.channel.seal("")), std::string());
        UPDRAFT_COMPARE(*pair.host.channel.open(pair.viewer.channel.seal("back")), std::string("back"));

        // another key, or another transcript, gives another channel and another code
        auto other = Handshake::viewer(Handshake::KeyPair::make(), pair.h.publicKey, "t");
        const auto moved = Handshake::viewer(pair.v, pair.h.publicKey, "u");

        REQUIRE(!pair.host.channel.open("short"));
        REQUIRE(!other->channel.open(pair.host.channel.seal("x")));
        REQUIRE(moved->code != pair.viewer.code);
        REQUIRE(!Handshake::host(pair.h, std::string(32, '\0'), "t")); // a key that would fix the shared secret
        REQUIRE(!Handshake::host(pair.h, "short", "t"));
    }

    void replayReorderDropAndTamperingAreRefused()
    {
        Pair pair;
        const std::string sealed = pair.host.channel.seal("a");
        const std::string text = pair.host.channel.seal("b");
        const std::string otherSealed = pair.host.channel.seal("c");

        REQUIRE(!pair.viewer.channel.open(text)); // out of order
        REQUIRE(pair.viewer.channel.open(sealed));
        REQUIRE(!pair.viewer.channel.open(sealed));      // again
        REQUIRE(!pair.viewer.channel.open(otherSealed)); // b went missing

        for (std::size_t i = 0; i < text.size(); ++i)
        {
            std::string bad = text;
            bad[i] = char(bad[i] ^ 1);

            REQUIRE(!pair.viewer.channel.open(bad));
        }

        REQUIRE(!pair.host.channel.open(sealed)); // its own words sent back
        REQUIRE(pair.viewer.channel.open(text));  // none of that moved the counter
    }

    // The console says three lines for each notch of the wheel; the machine turns its own by one.
    void threeLinesAreANotch()
    {
        UPDRAFT_COMPARE(WheelNotches::of(3), 1.0);

        WheelNotches notches;

        UPDRAFT_COMPARE(notches.add(3), 1);
        UPDRAFT_COMPARE(notches.add(-6), -2);
        UPDRAFT_COMPARE(notches.add(1), 0);
        UPDRAFT_COMPARE(notches.add(1.5), 0);
        UPDRAFT_COMPARE(notches.add(1), 1);
        UPDRAFT_COMPARE(notches.add(-3), 0); // half a line was left
    }

    void messagesReadBack()
    {
        using M = Messages;
        const std::string data(1000, 'd');

        M::Welcome welcome
        {
            Scope::Control,
            true,
            90,
            1,
            "test",
            { { "One", 1920, 1080, true }, { "Two", 800, 600, false } }
        };

        const std::vector<Wire::Any> all
        {
            M::Ready
            {
                { Codec::H264, Codec::Tiles },
                30
            },
            InputEvent::move(1, 0.25, 0.75),
            InputEvent::press(MouseButton::Middle, true),
            InputEvent::scroll(-1.5, 3),
            InputEvent::key(0x04, true),
            InputEvent::type("grüß"),
            M::Ack
            {
                7
            },
            M::NeedKey{},
            M::Select
            {
                2
            },
            M::Ping
            {
                99
            },
            M::PlayMacro
            {
                "{}"
            },
            M::StopMacro{},
            welcome,
            M::Video
            {
                5,
                Codec::H264,
                true,
                1920,
                1080,
                123,
                1000,
                0,
                data
            },
            M::Pong
            {
                99
            },
            M::Notice
            {
                "view-only"
            },
            M::MacroState
            {
                true,
                false,
                1,
                2,
                ""
            },
            M::Bye
            {
                "expired"
            }
        };

        for (std::size_t i = 0; i < all.size(); ++i)
        {
            const std::string bytes = Wire::encode(all[i]);
            const auto back = Wire::decode(bytes);

            REQUIRE_MESSAGE(back, "message " << i);
            UPDRAFT_COMPARE(back->index(), all[i].index());
            UPDRAFT_COMPARE(Wire::encode(*back), bytes);
            REQUIRE_MESSAGE((!Wire::decode(bytes + "x") || std::holds_alternative<M::Video>(all[i])), "message " << i);

            for (std::size_t n = 0; n < std::min<std::size_t>(bytes.size(), 40); ++n)
            {
                if (!std::holds_alternative<M::Video>(all[i]))
                {
                    REQUIRE(!Wire::decode(bytes.substr(0, n)));
                }
            }
        }

        M::Video past
        {
            5,
            Codec::Tiles,
            true,
            100,
            100,
            0,
            999,
            0,
            data
        };

        REQUIRE(!Wire::decode(Wire::encode(past))); // more data than the packet has
        past = { 5, Codec::Tiles, true, 60000, 100, 0, 1000, 0, data };
        REQUIRE(!Wire::decode(Wire::encode(past)));
    }

    // A system types slowly, so nobody may keep a session busy with one long text.
    void typedTextIsShort()
    {
        const std::string most(InputEvent::kMaxText, 'a');

        REQUIRE(Wire::decode(Wire::encode(InputEvent::type(most))));
        REQUIRE(!Wire::decode(Wire::encode(InputEvent::type(most + 'a'))));
    }

    // Windows 11's Notepad mixes up characters that come faster.
    void typedCharactersKeepApart()
    {
        TypingPace pace;
        const auto now = Clock::now();

        REQUIRE(pace.due() <= now); // the first one at once
        pace.typed(now);
        REQUIRE(pace.due() == now + TypingPace::kPause);
        REQUIRE(milliseconds(fleet::Macro::kCharMs) >= TypingPace::kPause); // or a macro would take longer than it says
    }

    // What a lighter session adds. Without it not a byte is another than before.
    void lighterMessagesReadBack()
    {
        using M = Messages;

        M::Welcome welcome
        {
            Scope::View,
            false,
            90,
            0,
            "test",
            { { "One", 1920, 1080, true } },
            true,
            false
        };

        M::Welcome plain = welcome;
        plain.lighter = false;

        M::Ready ready
        {
            { Codec::Tiles },
            30
        };

        M::Ready light = ready;
        light.lighter = true;

        UPDRAFT_COMPARE(Wire::encode(light).size(), Wire::encode(ready).size() + 1);
        UPDRAFT_COMPARE(Wire::encode(welcome).size(), Wire::encode(plain).size() + 1);
        REQUIRE(!std::get<M::Ready>(*Wire::decode(Wire::encode(ready))).lighter);
        REQUIRE(std::get<M::Ready>(*Wire::decode(Wire::encode(light))).lighter);
        REQUIRE(!std::get<M::Welcome>(*Wire::decode(Wire::encode(welcome))).pointerApart);
        welcome.pointerApart = true;
        REQUIRE(std::get<M::Welcome>(*Wire::decode(Wire::encode(welcome))).pointerApart);

        const M::Moves moves
        {
            3,
            9,
            { { 34, -34 }, { 0, 1 }, { -65535, 65535 } }
        };

        const std::string bytes = Wire::encode(moves);
        const auto back = std::get<M::Moves>(*Wire::decode(bytes));

        REQUIRE((back.display == 3 && back.ack == 9 && back.steps == moves.steps));

        for (std::size_t n = 0; n < bytes.size(); ++n)
        {
            REQUIRE(!Wire::decode(bytes.substr(0, n)));
        }

        UPDRAFT_COMPARE(Wire::encode(M::Moves
        {
            0,
            0,
            { { 34, -34 } }
        }).size(), std::size_t(5)); // two pixels
        REQUIRE(!Wire::decode(Wire::encode(M::Moves
        {
            0,
            0,
            {}
        })));
        REQUIRE(!Wire::decode(Wire::encode(M::Moves
        {
            0,
            0,
            std::vector<std::pair<int, int>>(65, { 1, 1 })
        })));
        REQUIRE(!Wire::decode(Wire::encode(M::Pace
        {
            0
        })));
        REQUIRE(!Wire::decode(Wire::encode(M::PointerLook
        {
            300,
            10,
            0,
            0,
            "x"
        })));
        REQUIRE(!Wire::decode(Wire::encode(M::PointerLook
        {
            10,
            10,
            10,
            0,
            "x"
        }))); // it points from outside itself

        Trail here;
        Trail there;

        for (const auto& [x, y] : { std::pair{ 0.5, 0.5 }, { 1.0, 0.0 }, { 0.25, 0.999 } })
        {
            const auto follow = there.follow(0, here.stepTo(x, y));

            REQUIRE((follow && std::abs(follow->x - x) < 1e-5 && std::abs(follow->y - y) < 1e-5));
        }

        REQUIRE(!there.follow(0, { 65535, 0 }));
    }

    void aPointerIsToldOnlyWhenItIsNews()
    {
        std::vector<Pointer> told;

        const auto sink = [&](Pointer p)
        {
            told.push_back(std::move(p));
        };

        PointerTeller teller(sink);
        const auto look = std::make_shared<Pointer::Look>();

        teller.tell(true, 0, 0, 101, 51, look);
        teller.tell(true, 0, 0, 101, 51);
        teller.tell(true, 50, 50, 101, 51);
        REQUIRE((told.size() == 2 && told[1].x == 0.5 && told[1].y == 1.0 && !told[1].look));
        teller.tell(false, 9, 9, 101, 51);
        teller.tell(false, 20, 9, 101, 51); // hidden is hidden
        REQUIRE((told.size() == 3 && !told[2].visible));

        // Linux with nobody there: which pixel points is learned from where input put it.
        Picture cross(24, 24);

        for (int i = 0; i < 24; ++i)
        {
            cross.data()[12 * cross.stride() + i * 4 + 3] = cross.data()[i * cross.stride() + 12 * 4 + 3] = 255;
        }

        HotSpot hot;

        hot.see(cross);
        REQUIRE((hot.x() == 12 && hot.y() == 0)); // the topmost, a guess
        REQUIRE(hot.put(500, 300, 488, 288));
        REQUIRE((hot.x() == 12 && hot.y() == 12));
        REQUIRE(!hot.put(500, 300, 488, 288));
        REQUIRE(!hot.put(500, 300, 100, 100)); // somebody else moved it
        REQUIRE((hot.x() == 12 && hot.y() == 12));
    }

    void pointersArePackedAndOpened()
    {
        PointerShape shape; // a text cursor, which inverts what is behind it
        shape.width = 5;
        shape.height = 8;

        shape.argb.assign(40, 0);
        shape.invert.assign(40, 0);

        for (std::size_t y = 0; y < 8; ++y)
        {
            shape.invert[y * 5 + 2] = 1;
        }

        const auto look = PointerPack::look(shape, 2, 4);
        const auto packed = PointerPack::pack(*look);
        const auto back = PointerPack::open(*packed);

        REQUIRE((back && samePixels(*back->image, *look->image) && back->hotX == 2 && back->hotY == 4));

        const auto pixel = [&](int x)
        {
            std::uint32_t c;

            std::memcpy(&c, back->image->pixels() + x * 4, 4);
            return c;
        };

        REQUIRE((pixel(2) == 0xFF000000u && pixel(1) == 0xFFFFFFFFu && pixel(0) == 0)); // seen on black and on white

        auto bad = *packed;
        bad.height = 9;

        REQUIRE(!PointerPack::open(bad));

        const auto large = PointerPack::pack({ std::make_shared<Picture>(512, 300), 256, 150 });

        REQUIRE((large && large->width == 256 && large->height == 150 && large->hotX == 128 && large->hotY == 75));
        REQUIRE(!PointerPack::pack({ nullptr, 0, 0 }));
    }

    // Two windows in turn, then the same page moved: what was there before is not sent again.
    void keptTilesNameWhatTheOtherSideHas()
    {
        KeptTilesEncoder enc;
        KeptTilesDecoder dec;
        std::string err;
        const auto start = Clock::now();
        int second = 0;

        const auto show = [&](const std::shared_ptr<Picture>& now)
        {
            const auto encoded = enc.encode({ now, {}, start + std::chrono::seconds(second++) }, false, &err);

            REQUIRE_MESSAGE(encoded, err);

            const ImagePtr shown = dec.decode(*encoded, &err);

            REQUIRE_MESSAGE(shown, err);
            REQUIRE(samePixels(*shown, *now));
            return encoded->data.size();
        };

        const auto pattern = TestDesktop::pattern(1000, 700, 0, 0);
        const auto otherPattern = TestDesktop::pattern(1000, 700, 20, 0);

        show(pattern);

        const std::size_t first = show(otherPattern);

        show(pattern);

        const std::size_t again = show(otherPattern);

        REQUIRE_MESSAGE((enc.last().kept > 50 && again * 5 < first), again << " of " << first);

        // the pattern's "text" goes up by a line with each picture
        auto moved = std::make_shared<Picture>(*otherPattern);

        for (int y = 0; y < 640; ++y)
        {
            std::memcpy(moved->data() + y * moved->stride(), otherPattern->pixels() + (y + 37) * otherPattern->stride(),
                        std::size_t(otherPattern->stride()));
        }

        show(moved);
        REQUIRE_MESSAGE(enc.last().copied > enc.last().fresh,
                        enc.last().copied << " copied, " << enc.last().fresh << " fresh");

        // Drawn by nobody but the one who has the pictures before.
        const auto encoded = enc.encode({ pattern, {}, start + std::chrono::seconds(second) }, false, &err);
        KeptTilesDecoder late;

        REQUIRE(!late.decode(*encoded, &err));

        const auto key = enc.encode({ pattern, {}, start + std::chrono::seconds(second) }, true, &err);

        REQUIRE((key->key && late.decode(*key, &err)));
        REQUIRE(!late.decode(*encoded, &err)); // its shelf is empty
    }

    void tilesAreLosslessAndSmall()
    {
        TilesEncoder enc;
        TilesDecoder dec;
        std::string err;

        for (int i = 0; i < 6; ++i)
        {
            const auto now = TestDesktop::pattern(1000, 700, i, 0);
            const auto encoded =
                enc.encode(frameOf(now, i ? TestDesktop::changed(1000, 700, i) : std::vector<Rect>{}), false, &err);

            REQUIRE_MESSAGE(encoded, err);
            UPDRAFT_COMPARE(encoded->key, i == 0);

            const ImagePtr shown = dec.decode(*encoded, &err);

            REQUIRE_MESSAGE(shown, err);
            REQUIRE(samePixels(*shown, *now));
        }

        const auto same = enc.encode(frameOf(TestDesktop::pattern(1000, 700, 5, 0)), false, &err);

        REQUIRE((same && same->data.empty()));

        auto dot = TestDesktop::pattern(1000, 700, 5, 0);
        dot->data()[0] ^= 0xFF;

        UPDRAFT_COMPARE(enc.encode(frameOf(dot), false, &err)->data.size() < 9000, true); // one tile

        const auto small = enc.encode(frameOf(TestDesktop::pattern(130, 65, 0, 0)), false, &err); // another size

        REQUIRE((small->key && samePixels(*dec.decode(*small, &err), *TestDesktop::pattern(130, 65, 0, 0))));

        TilesDecoder fresh;
        Packet notKey = *small;
        notKey.key = false;

        REQUIRE(!fresh.decode(notKey, &err));
    }

    // One tile of every size and number of colours, through both ways to give its pixels.
    void runTilesAreLossless()
    {
        test::Random rng(0x9A17);
        RunTiles tiles;
        std::string err;
        for (int round = 0; round < 400; ++round)
        {
            const int w = 1 + int(rng.bounded(64u));
            const int h = 1 + int(rng.bounded(64u));
            const int colours = 1 + int(rng.bounded(round % 3 ? 20u : 256u));
            std::vector<std::uint32_t> palette(256);
            std::vector<std::uint32_t> rgb(std::size_t(w * h));

            for (auto& c : palette)
            {
                c = rng.bounded(1u << 24);
            }

            std::vector<std::uint8_t> numbers(rgb.size());

            const std::uint32_t change = 1 + rng.bounded(12u); // how long runs are
            for (std::size_t i = 0; i < rgb.size(); ++i)
            {
                const bool above = i >= std::size_t(w) && rng.bounded(3u);

                numbers[i] = above                      ? numbers[i - std::size_t(w)]
                             : i && rng.bounded(change) ? numbers[i - 1]
                                                        : std::uint8_t(rng.bounded(std::uint32_t(colours)));
                rgb[i] = palette[numbers[i]];
            }

            if (round % 10 == 0)
            {
                for (auto& c : rgb)
                {
                    c = rng.bounded(1u << 24); // a photograph
                }
            }

            Packet packet
            {
                Codec::RunTiles,
                true,
                w,
                h,
                {}
            };

            tiles.add(&packet.data, 0, rgb.data(), w, h);
            REQUIRE(packet.data.size() <= RunTiles::kMaxTile);

            RunTilesDecoder dec;
            ImagePtr shown = dec.decode(packet, &err);

            REQUIRE_MESSAGE(shown, err);

            const auto pixel = [&shown](std::size_t i)
            {
                const auto* b = shown->pixels() + i * 4;

                return std::uint32_t(b[2]) << 16 | std::uint32_t(b[1]) << 8 | b[0];
            };

            for (std::size_t i = 0; i < rgb.size(); ++i)
            {
                REQUIRE(pixel(i) == rgb[i]);
            }

            if (round % 10 == 0)
            {
                continue;
            }

            packet.data.clear();
            tiles.add(&packet.data, 0, numbers.data(), palette.data(), w, h);
            shown = dec.decode(packet, &err);
            REQUIRE_MESSAGE(shown, err);

            for (std::size_t i = 0; i < rgb.size(); ++i)
            {
                REQUIRE(pixel(i) == rgb[i]);
            }
        }
    }

    void runTilesAreStrict()
    {
        const auto packet = [](std::string data, bool key = true)
        {
            return Packet
            {
                Codec::RunTiles,
                key,
                130,
                65,
                std::move(data)
            };
        }; // 3 x 2 tiles

        std::string all;
        std::string err;

        for (std::uint32_t i = 0; i < 6; ++i)
        {
            RunTiles::addPlain(&all, i, 0x102030);
        }

        RunTilesDecoder dec;

        REQUIRE(!dec.decode(packet(all, false), &err));                    // nothing to change yet
        REQUIRE(!dec.decode(packet(all.substr(0, all.size() - 9)), &err)); // a key picture without its last tile

        const ImagePtr first = dec.decode(packet(all), &err);

        REQUIRE_MESSAGE(first, err);

        const auto tile = [](char n, const std::string& rest)
        {
            return std::string{ n, 0, 0, 0 } + rest;
        };

        // two colours; 64 pixels of the second
        const std::string two = std::string("\2\0\0\0\0\xFF\xFF\xFF", 8);
        const std::string row = std::string("\x7E\1", 2);

        // tile 5 is 2 pixels wide and one high
        REQUIRE(dec.decode(packet(tile(5, two + std::string("\1\x40", 2)), false), &err));
        UPDRAFT_COMPARE(int(first->pixels()[0]), 0x30); // the picture before it is still what it was

        const std::string bad[] =
        {
            tile(6, two + std::string("\1\x40", 2)), tile(5, two + std::string("\1\x41", 2)) /* the rest of a byte */,
            tile(5, two + std::string("\2\x40", 2)), tile(5, two + "\1"), tile(5, two),
            tile(5, two + std::string("\1\x40\0", 3)), tile(5, two + std::string("\x40\2", 2)) /* no such colour */,
            tile(5, two + "\x81"), tile(5, two + "\xC0"), tile(5, std::string("\1\1", 2)), tile(1, two + row + "\xFF"),
            tile(1, two + row.substr(0, 2) + "\x80\xC0"), all.substr(9, 9) + all.substr(0, 9),
            all.substr(0, 9) + all.substr(0, 9)
        };

        for (const std::string& b : bad)
        {
            REQUIRE_MESSAGE(!dec.decode(packet(b, false), &err), "case " << (&b - bad));
        }

        REQUIRE(dec.decode(packet(tile(1, two + row + "\xFE"), false), &err)); // 63 rows as the first
    }

    // The system's own codec, on made-up pictures. A platform without one is a tiles-only platform, said out loud.
    void systemCodecDecodesWhatItEncodes()
    {
        const auto enc = Codecs::encoder(Codec::H264);
        const auto dec = Codecs::decoder(Codec::H264);

        if (!enc || !dec)
        {
            UPDRAFT_SKIP("this platform offers no H.264 here");
        }

        std::string err;

        enc->configure({ 20'000'000, 60 });

        ImagePtr shown;

        for (int i = 0; i < 8; ++i)
        {
            const auto encoded = enc->encode(frameOf(TestDesktop::pattern(1280, 720, i, 0)), i == 5, &err);

            REQUIRE_MESSAGE(encoded, err);

            if (encoded->data.empty())
            {
                continue;
            }

            if (i == 0 || i == 5)
            {
                REQUIRE(encoded->key);
            }

            shown = dec->decode(*encoded, &err);
            REQUIRE_MESSAGE(shown, err);
        }

        UPDRAFT_COMPARE(shown->width(), 1280);

        const auto want = TestDesktop::pattern(1280, 720, 7, 0);
        std::int64_t off = 0;

        for (int y = 0; y < 720; y += 7)
        {
            for (int x = 0; x < 1280 * 4; ++x)
            {
                if (x % 4 != 3)
                {
                    off += std::abs(int(shown->pixels()[y * shown->stride() + x]) -
                                    int(want->pixels()[y * want->stride() + x]));
                }
            }
        }

        REQUIRE_MESSAGE(off / (103 * 1280 * 3) < 20, "mean error " << off / (103 * 1280 * 3));

        Packet junk
        {
            Codec::H264,
            true,
            1280,
            720,
            std::string("\0\0\0\1\x65garbage", 12)
        };

        REQUIRE(!Codecs::decoder(Codec::H264)->decode(junk, &err));
    }

    // What a Linux graphics card is given to say about its pictures, read by this system's decoder: a picture as plain
    // numbers, then "as before".
    void headersForAGraphicsCard()
    {
        const auto decoder = Codecs::decoder(Codec::H264);

        if (!decoder)
        {
            UPDRAFT_SKIP("this platform offers no H.264 here");
        }

        std::string err;
        std::uint32_t keys = 0;
        for (const auto& [w, h] : { std::pair{ 320, 240 }, { 1366, 768 }, { 1920, 1080 } })
        {
            const H264Headers headers(w, h, 60);
            const int across = headers.blocksAcross();
            const int down = headers.blocksDown();

            const auto grey = [&](int x, int y)
            {
                return std::uint8_t(40 + (x * 3 + y * 7) % 170);
            }; // of a block

            BitWriter key;

            H264Headers::slice(&key, true, 0, ++keys);

            for (int y = 0; y < down; ++y)
            {
                for (int x = 0; x < across; ++x)
                {
                    writeGreyBlock(&key, grey(x, y));
                }
            }

            key.stop();

            const ImagePtr first =
                decoder->decode({ Codec::H264, true, w, h, headers.sets() + H264Headers::unit(5, key).bytes }, &err);

            REQUIRE_MESSAGE(first, err << " at " << w);
            REQUIRE((first->width() == w && first->height() == h));

            const auto at = [](const Image& image, int x, int y)
            {
                return int(image.pixels()[y * image.stride() + x * 4 + 1]);
            };

            for (const auto& [x, y] : { std::pair{ 0, 0 }, { 5, 3 }, { w / 16 - 1, h / 16 - 1 } })
            {
                REQUIRE(std::abs(at(*first, x * 16 + 8, y * 16 + 8) - (grey(x, y) - 16) * 255 / 219) <= 3);
            }

            for (std::uint32_t n = 1; n < 4; ++n)
            {
                BitWriter same;

                H264Headers::slice(&same, false, n, keys);
                same.ue(std::uint32_t(across * down)); // all blocks skipped
                same.stop();

                const ImagePtr repeated =
                    decoder->decode({ Codec::H264, false, w, h, H264Headers::unit(1, same).bytes }, &err);

                REQUIRE_MESSAGE(repeated, err << " at " << w << ", " << n);
                REQUIRE(samePixels(*repeated, *first));
            }
        }

        UPDRAFT_COMPARE(H264Headers(1920, 1080, 60).level(), 42);
        UPDRAFT_COMPARE(H264Headers(3840, 2160, 60).level(), 52);

        BitWriter writer; // no start code inside a unit

        for (int i = 0; i < 5; ++i)
        {
            writer.bits(0, 8);
        }

        const auto unit = H264Headers::unit(1, writer);

        REQUIRE((AnnexB::units(unit.bytes).size() == 1 && unit.count == unit.bytes.size() * 8 &&
                 unit.bytes.size() == 5 + 5 + 2));
    }

    void keysMapBothWays()
    {
        std::set<int> mac;
        std::set<int> scan;
        std::set<int> evdev;
        std::set<int> haiku;
        for (const std::uint16_t u : fleet::Keys::all())
        {
            REQUIRE_MESSAGE((KeyMap::macKey(u) && KeyMap::windowsScan(u) && KeyMap::evdev(u) && KeyMap::haikuKey(u)),
                            fleet::Keys::name(u));
            UPDRAFT_COMPARE(*KeyMap::fromMac(*KeyMap::macKey(u)), u);
            UPDRAFT_COMPARE(*KeyMap::fromWindowsScan(*KeyMap::windowsScan(u)), u);
            UPDRAFT_COMPARE(*KeyMap::fromEvdev(*KeyMap::evdev(u)), u);
            REQUIRE((mac.insert(*KeyMap::macKey(u)).second && scan.insert(*KeyMap::windowsScan(u)).second &&
                     evdev.insert(*KeyMap::evdev(u)).second && haiku.insert(*KeyMap::haikuKey(u)).second));
        }

        UPDRAFT_COMPARE(int(*KeyMap::evdev(0x04)), 30);
        UPDRAFT_COMPARE(int(*KeyMap::haikuKey(0x04)), 0x3c); // A
        UPDRAFT_COMPARE(int(*KeyMap::haikuKey(0x64)), 0x69);
        UPDRAFT_COMPARE(int(*KeyMap::windowsScan(0x50)), 0x14B);
        UPDRAFT_COMPARE(int(*KeyMap::macKey(0x28)), 36);
        REQUIRE(!KeyMap::evdev(0x99));
    }

    void pacerStepsDownWhenAnswersComeLate()
    {
        const auto run = [](Pacer& p, Clock::time_point& now, std::uint32_t& frame, int frames, int roundTrip)
        {
            std::deque<std::pair<Clock::time_point, std::uint32_t>> due;

            for (int i = 0; i < frames * 17; ++i, now += milliseconds(1))
            {
                while (!due.empty() && due.front().first <= now)
                {
                    p.acknowledged(due.front().second, now);
                    due.pop_front();
                }

                p.check(now);

                if (!p.maySend(now))
                {
                    continue;
                }

                p.began(now);
                p.sent(++frame, now);
                due.push_back({ now + milliseconds(roundTrip), frame });
            }

            while (!due.empty())
            {
                p.acknowledged(due.front().second, due.front().first);
                due.pop_front();
            }
        };

        Pacer pacer(60, true);
        auto now = Clock::now();
        std::uint32_t frame = 0;
        const auto best = pacer.quality();

        run(pacer, now, frame, 120, 15);
        REQUIRE(pacer.quality() == best);
        run(pacer, now, frame, 60, 200);
        REQUIRE(pacer.quality().bitrate < best.bitrate);
        UPDRAFT_COMPARE(pacer.quality().scale, 1.0); // the picture only gets smaller after that
        run(pacer, now, frame, 600, 900);
        UPDRAFT_COMPARE(pacer.quality().fps, 15);
        UPDRAFT_COMPARE(pacer.quality().scale, 0.5);
        run(pacer, now, frame, 6000, 15);
        REQUIRE(pacer.quality() == best);

        Pacer lossless(30, false);

        UPDRAFT_COMPARE(lossless.quality().fps, 30);
        lossless.sent(1, now);
        lossless.sent(2, now);
        REQUIRE(!lossless.maySend(now + milliseconds(500))); // two on their way are enough
    }

    void timelineIsExactAndReleasesEverything()
    {
        const auto currentMacro = macro(
            R"([{"move":[0.5,0.5],"ms":80},{"click":"left","count":2},{"press":"shift"},{"key":"ctrl+shift+p"},{"release":"shift"},
            {"text":"aé\n"},{"drag":[[0,0],[1,1]],"ms":40},{"scroll":[1,-2]},{"wait":70}])");
        const auto expanded = MacroTimeline::expand(currentMacro);
        HeldInput held;
        int last = 0;
        std::string typed;

        for (const auto& e : expanded)
        {
            REQUIRE(e.atMs >= last);
            last = e.atMs;
            held.note(e.event);
            typed += e.event.text;
            REQUIRE(e.atMs <= currentMacro.durationMs());
        }

        REQUIRE(held.empty());
        UPDRAFT_COMPARE(typed, std::string("aé"));  // the new line is the Enter key
        UPDRAFT_COMPARE(expanded.front().atMs, 80); // from an unknown place it arrives at the end

        int shifts = 0;

        for (const auto& e : expanded)
        {
            shifts += e.event.kind == Kind::Key && e.event.usage == fleet::Keys::kShift;
        }

        UPDRAFT_COMPARE(shifts, 2); // the combination leaves the held key alone

        const auto from = MacroTimeline::expand(currentMacro, MacroTimeline::Point
        {
            0,
            0
        });

        UPDRAFT_COMPARE(from.front().atMs, 8);
        UPDRAFT_COMPARE(from.front().event.x, 0.05);
    }

    void playerKeepsTime()
    {
        TestDesktop desktop;
        std::string err;

        desktop.open(Scope::Control, &err);

        const auto currentMacro = macro(R"([{"key":"a"},{"wait":100},{"key":"b"},{"wait":60}])", R"("repeat":2,)");
        const auto start = Clock::now();
        const auto play = MacroPlayer(desktop).play(currentMacro);
        const auto took = Clock::now() - start;

        UPDRAFT_COMPARE(play.reason, std::string("done"));
        UPDRAFT_COMPARE(play.steps, 8);
        UPDRAFT_COMPARE(play.keys, 4);

        const auto in = desktop.injected();

        UPDRAFT_COMPARE(in.size(), std::size_t(8));

        // the third piece (b goes down) is due 150 ms in: never early, and late only by the machine's own delays
        const auto at = in[2].at - start;

        REQUIRE(at >= milliseconds(150));
        REQUIRE(at < milliseconds(230));
        REQUIRE(took >= milliseconds(currentMacro.durationMs()));
    }

    void everyEndLetsGo()
    {
        const auto currentMacro = macro(R"([{"press":"shift"},{"wait":5000},{"release":"shift"}])");

        const auto play = [&](TestDesktop& d, const std::function<void(MacroPlayer&)>& meanwhile)
        {
            std::string err;

            d.open(Scope::Control, &err);

            MacroPlayer player(d);

            player.setPauseLimit(milliseconds(150));

            const auto work = [&]
            {
                return player.play(currentMacro);
            };

            auto done = std::async(std::launch::async, work);

            const auto hasTyped = [&]
            {
                return !d.injected().empty() || done.wait_for(milliseconds(0)) == std::future_status::ready;
            };

            REQUIRE(test::Wait::until(hasTyped));
            meanwhile(player);

            const auto otherDone = done.get();

            REQUIRE(d.holdsNothing());
            return otherDone;
        };

        TestDesktop desktop;
        TestDesktop testDesktop;
        TestDesktop otherDesktop;
        TestDesktop nextDesktop;

        const auto stopHere = [](MacroPlayer& p)
        {
            p.stop("ended-here");
        };

        UPDRAFT_COMPARE(play(desktop, stopHere).reason, std::string("ended-here"));

        const auto lockSession = [&](MacroPlayer&)
        {
            testDesktop.setSession(SessionState::Locked);
        };

        UPDRAFT_COMPARE(play(testDesktop, lockSession).reason, std::string("locked"));

        const auto useLocally = [&](MacroPlayer&)
        {
            std::this_thread::sleep_for(milliseconds(350));
            otherDesktop.useLocally();
        };

        UPDRAFT_COMPARE(play(otherDesktop, useLocally).reason, std::string("interrupted"));
        nextDesktop.refuseInput(true);

        const auto ignoreStart = [](MacroPlayer&) {};
        const auto currentPlay = play(nextDesktop, ignoreStart);

        UPDRAFT_COMPARE(currentPlay.reason, std::string("input"));
        UPDRAFT_COMPARE(currentPlay.steps, 0);
    }

    void continueGoesOnWhereItStopped()
    {
        std::string err;
        TestDesktop d2;

        d2.open(Scope::Control, &err);

        std::atomic<bool> isPaused{ false };

        const auto progress = [&](const MacroPlayer::Progress& s)
        {
            isPaused = s.paused;
        };

        MacroPlayer player(d2, progress);

        player.setPauseLimit(std::chrono::seconds(10));

        const auto work = [&]
        {
            return player.play(macro(R"([{"press":"shift"},{"wait":700},{"key":"a"},{"release":"shift"}])"));
        };

        auto second = std::async(std::launch::async, work);

        std::this_thread::sleep_for(milliseconds(400));
        d2.useLocally();

        const auto done = [&]
        {
            return isPaused.load();
        };

        REQUIRE(test::Wait::until(done));
        std::this_thread::sleep_for(milliseconds(50));
        player.resume();
        UPDRAFT_COMPARE(second.get().reason, std::string("done"));

        int downs = 0;

        for (const auto& i : d2.injected())
        {
            downs += i.event.kind == Kind::Key && i.event.usage == fleet::Keys::kShift && i.event.down;
        }

        UPDRAFT_COMPARE(downs, 2); // held again after the pause
        REQUIRE(d2.holdsNothing());
    }

    // A macro sent as a command ends at the owner's limit, whether it plays or waits for the person.
    void aRunEndsAtItsLimit()
    {
        for (const bool paused : { false, true })
        {
            TestDesktop desktop;
            std::promise<MacroPlayer::Progress> done;
            const auto start = Clock::now();

            const auto ended = [&](const auto& p)
            {
                done.set_value(p);
            };

            MacroRun run(desktop, macro(R"([{"press":"shift"},{"wait":60000},{"release":"shift"}])"), milliseconds(700),
                         {}, ended);

            run.start();

            if (paused)
            {
                std::this_thread::sleep_for(milliseconds(400));
                desktop.useLocally();
            }

            auto result = done.get_future();

            REQUIRE(result.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
            UPDRAFT_COMPARE(result.get().reason, std::string("expired"));
            REQUIRE(Clock::now() - start < milliseconds(3000));
            REQUIRE(desktop.holdsNothing());
        }
    }

    void noStepAfterALock()
    {
        TestDesktop desktop;
        std::string err;

        desktop.open(Scope::Control, &err);

        const auto currentMacro = macro(R"([{"text":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}])");
        MacroPlayer player(desktop);

        const auto work = [&]
        {
            return player.play(currentMacro);
        };

        auto done = std::async(std::launch::async, work);

        const auto hasTypedMore = [&]
        {
            return desktop.injected().size() > 5;
        };

        REQUIRE(test::Wait::until(hasTypedMore));
        desktop.setSession(SessionState::Locked);

        const std::size_t then = desktop.injected().size();

        UPDRAFT_COMPARE(done.get().reason, std::string("locked"));
        REQUIRE(desktop.injected().size() <= then + 1);
    }

    void whatIsNotLetGoStaysToBeLetGo()
    {
        HeldInput input;

        input.note(InputEvent::key(0x04, true));
        input.note(InputEvent::press(MouseButton::Left, true));

        int asked = 0;

        const auto version = [&](const InputEvent& e)
        {
            ++asked;
            REQUIRE(!e.down);
            return e.kind == Kind::Button;
        };

        input.release(version);
        UPDRAFT_COMPARE(asked, 2);

        const auto left = input.takeReleases();

        UPDRAFT_COMPARE(left.size(), std::size_t(1));
        UPDRAFT_COMPARE(int(left[0].usage), 0x04);
    }

    void recorderWritesWhatAPersonWould()
    {
        auto now = Clock::now();

        const auto after = [&now](int ms)
        {
            return now += milliseconds(ms);
        };

        MacroRecorder recorder;

        recorder.add(InputEvent::move(0, 0.1, 0.1), now);
        recorder.add(InputEvent::move(0, 0.5, 0.25), after(10));

        for (int i = 0; i < 2; ++i)
        {
            recorder.add(InputEvent::press(MouseButton::Left, true), after(60));
            recorder.add(InputEvent::press(MouseButton::Left, false), after(40));
        }

        recorder.add(InputEvent::key(fleet::Keys::kCtrl, true), after(200));
        recorder.add(InputEvent::key(0x06, true), after(20));
        recorder.add(InputEvent::key(0x06, true), after(5)); // the viewer's auto-repeat
        recorder.add(InputEvent::key(0x06, false), after(20));
        recorder.add(InputEvent::key(fleet::Keys::kCtrl, false), after(20));
        recorder.add(InputEvent::press(MouseButton::Left, true), after(10));
        recorder.add(InputEvent::move(0, 0.75, 0.5), after(100));
        recorder.add(InputEvent::press(MouseButton::Left, false), after(100));
        recorder.add(InputEvent::scroll(0, 1), after(10));
        recorder.add(InputEvent::scroll(0, 2), after(10));

        const std::string got = recorded(recorder);

        UPDRAFT_COMPARE(
            got,
            std::string(
                R"([{"move":[0.5,0.25]},{"click":"left","count":2},{"wait":200},{"key":"ctrl+c"},{"drag":[[0.5,0.25],[0.75,0.5]],"ms":200},{"scroll":[0,3]}])"));

        MacroRecorder held; // shift around a click stays a press and a release

        held.add(InputEvent::key(fleet::Keys::kShift, true), now);
        held.add(InputEvent::press(MouseButton::Left, true), after(10));
        held.add(InputEvent::press(MouseButton::Left, false), after(10));
        held.add(InputEvent::key(0x04, true), after(10));

        const auto result = held.finish("x"); // still held at the end
        std::string why;

        REQUIRE_MESSAGE(fleet::Macro::parse(fleet::Macro::pretty(*result), &why), why << fleet::Macro::pretty(*result));
        REQUIRE(result->steps.front().kind == fleet::MacroStep::Kind::Press);
        REQUIRE(!MacroRecorder().finish("empty"));
    }

    void scaledPicturesKeepTheirColours()
    {
        Picture picture(8, 8);

        for (int i = 0; i < 64; ++i)
        {
            std::memcpy(picture.data() + i * 4, "\x10\x20\x30\xFF", 4);
        }

        const auto half = Picture::scaled(picture, 5, 3);
        for (int i = 0; i < 15; ++i)
        {
            UPDRAFT_COMPARE(std::memcmp(half->pixels() + i * 4, "\x10\x20\x30\xFF", 4), 0);
        }
    }

    // The person's own input while somebody else controls the desktop: nothing gets through but the way out.
    void theLocalInputIsHeld()
    {
        using A = LocalHold::Answer;
        using std::chrono::milliseconds;
        LocalHold hold;
        auto now = Clock::now();

        const auto press = [&](std::uint32_t code, bool escape = false)
        {
            const auto key = hold.key(code, escape, true, now);

            hold.key(code, escape, false, now);
            return key;
        };

        REQUIRE((press(4) == A::Passes && hold.other(now) == A::Passes && hold.since() == Clock::time_point{}));
        REQUIRE(hold.key(5, false, true, now) == A::Passes); // down when it begins: its release still counts
        hold.set(true, now);
        REQUIRE((hold.on(now) && hold.since() == now));
        REQUIRE(hold.key(5, false, false, now) == A::Passes);
        REQUIRE(hold.key(77, false, false, now) == A::Passes); // one nobody knew about
        REQUIRE(
            (press(4) == A::Swallowed && hold.other(now) == A::Swallowed && hold.button(1, true, now) == A::Swallowed));
        hold.set(false, now);
        REQUIRE((hold.button(1, false, now) == A::Swallowed &&
                 hold.button(1, true, now) == A::Passes)); // no release without its press

        // it lapses when nobody renews it
        hold.set(true, now);
        now += LocalHold::kLapse - milliseconds(1);
        REQUIRE(hold.on(now));
        hold.set(true, now);
        now += LocalHold::kLapse - milliseconds(1);
        REQUIRE(hold.on(now));
        now += milliseconds(1);
        REQUIRE((!hold.on(now) && press(4) == A::Passes));

        // three times Escape: not one that is held down, not slowly, and nothing between them
        hold.set(true, now);

        for (int i = 0; i < 10; ++i)
        {
            REQUIRE(hold.key(1, true, true, now) == A::Swallowed);
        }

        hold.key(1, true, false, now);
        now += LocalHold::kOutWithin + milliseconds(1);
        hold.set(true, now);
        REQUIRE((press(1, true) == A::Swallowed && press(1, true) == A::Swallowed && press(4) == A::Swallowed &&
                 press(1, true) == A::Swallowed && press(1, true) == A::Swallowed));
        REQUIRE(press(1, true) == A::Out);
        REQUIRE((!hold.on(now) && press(4) == A::Passes)); // at once, whatever the session does
        hold.set(true, now);
        REQUIRE(!hold.on(now)); // and it does not begin again by itself
        hold.set(false, now);
        hold.set(true, now);
        REQUIRE(hold.on(now));
    }

private:
    static void writeGreyBlock(BitWriter* out, std::uint8_t grey)
    {
        out->ue(25); // plain numbers
        out->align();

        for (int i = 0; i < 384; ++i)
        {
            out->bits(i < 256 ? grey : 128u, 8);
        }
    }
};

UPDRAFT_CASE(TstDesk, bothSidesAgreeAndShowTheSameCode)
UPDRAFT_CASE(TstDesk, replayReorderDropAndTamperingAreRefused)
UPDRAFT_CASE(TstDesk, messagesReadBack)
UPDRAFT_CASE(TstDesk, threeLinesAreANotch)
UPDRAFT_CASE(TstDesk, tilesAreLosslessAndSmall)
UPDRAFT_CASE(TstDesk, runTilesAreLossless)
UPDRAFT_CASE(TstDesk, runTilesAreStrict)
UPDRAFT_CASE(TstDesk, typedTextIsShort)
UPDRAFT_CASE(TstDesk, typedCharactersKeepApart)
UPDRAFT_CASE(TstDesk, lighterMessagesReadBack)
UPDRAFT_CASE(TstDesk, headersForAGraphicsCard)
UPDRAFT_CASE(TstDesk, pointersArePackedAndOpened)
UPDRAFT_CASE(TstDesk, aPointerIsToldOnlyWhenItIsNews)
UPDRAFT_CASE(TstDesk, keptTilesNameWhatTheOtherSideHas)
UPDRAFT_CASE(TstDesk, systemCodecDecodesWhatItEncodes)
UPDRAFT_CASE(TstDesk, keysMapBothWays)
UPDRAFT_CASE(TstDesk, pacerStepsDownWhenAnswersComeLate)
UPDRAFT_CASE(TstDesk, timelineIsExactAndReleasesEverything)
UPDRAFT_CASE(TstDesk, playerKeepsTime)
UPDRAFT_CASE(TstDesk, everyEndLetsGo)
UPDRAFT_CASE(TstDesk, continueGoesOnWhereItStopped)
UPDRAFT_CASE(TstDesk, aRunEndsAtItsLimit)
UPDRAFT_CASE(TstDesk, noStepAfterALock)
UPDRAFT_CASE(TstDesk, whatIsNotLetGoStaysToBeLetGo)
UPDRAFT_CASE(TstDesk, recorderWritesWhatAPersonWould)
UPDRAFT_CASE(TstDesk, scaledPicturesKeepTheirColours)
UPDRAFT_CASE(TstDesk, theLocalInputIsHeld)
