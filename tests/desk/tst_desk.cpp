// The parts of a screen-sharing session that need no network and no screen: the sealed channel, messages, tiles, key
// numbers, pacing, and macros played into and recorded from the test desktop.
#include "updraft/desk/Channel.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/KeyMap.h"
#include "updraft/desk/MacroPlayer.h"
#include "updraft/desk/MacroRecorder.h"
#include "updraft/desk/Pacer.h"
#include "updraft/desk/TestDesktop.h"
#include "updraft/desk/Tiles.h"
#include "updraft/desk/Wire.h"

#include "Test.h"

#include <cstring>
#include <future>
#include <set>

using namespace updraft;
using namespace updraft::desk;
using std::chrono::milliseconds;
using Kind = InputEvent::Kind;

namespace {

struct Pair {
    Handshake::KeyPair h = Handshake::KeyPair::make(), v = Handshake::KeyPair::make();
    Handshake::Keys host = *Handshake::host(h, v.publicKey, "t"), viewer = *Handshake::viewer(v, h.publicKey, "t");
};

bool samePixels(const Image &a, const Image &b)
{
    if (a.width() != b.width() || a.height() != b.height()) return false;
    for (int y = 0; y < a.height(); ++y)
        if (std::memcmp(a.pixels() + y * a.stride(), b.pixels() + y * b.stride(), std::size_t(a.width()) * 4) != 0) return false;
    return true;
}

Frame frameOf(ImagePtr image, std::vector<Rect> dirty = {}) { return {std::move(image), std::move(dirty), Clock::now()}; }

fleet::Macro macro(const std::string &steps, const std::string &head = {})
{
    std::string why;
    auto m = fleet::Macro::parse(R"({"name":"m",)" + head + R"("steps":)" + steps + "}", &why);
    REQUIRE_MESSAGE(m, why);
    return *m;
}

std::string recorded(MacroRecorder &r) { return fleet::Macro::toJson(*r.finish("r"))["steps"].dump(); }

} // namespace

class TstDesk {
public:
    void bothSidesAgreeAndShowTheSameCode()
    {
        Pair p;
        UPDRAFT_COMPARE(p.host.code, p.viewer.code);
        UPDRAFT_COMPARE(p.host.code.size(), std::size_t(6));
        UPDRAFT_COMPARE(*p.viewer.channel.open(p.host.channel.seal("one")), std::string("one"));
        UPDRAFT_COMPARE(*p.viewer.channel.open(p.host.channel.seal("")), std::string());
        UPDRAFT_COMPARE(*p.host.channel.open(p.viewer.channel.seal("back")), std::string("back"));
        // another key, or another transcript, gives another channel and another code
        auto other = Handshake::viewer(Handshake::KeyPair::make(), p.h.publicKey, "t");
        const auto moved = Handshake::viewer(p.v, p.h.publicKey, "u");
        REQUIRE(!p.host.channel.open("short"));
        REQUIRE(!other->channel.open(p.host.channel.seal("x")));
        REQUIRE(moved->code != p.viewer.code);
        REQUIRE(!Handshake::host(p.h, std::string(32, '\0'), "t"));   // a key that would fix the shared secret
        REQUIRE(!Handshake::host(p.h, "short", "t"));
    }

    void replayReorderDropAndTamperingAreRefused()
    {
        Pair p;
        const std::string a = p.host.channel.seal("a"), b = p.host.channel.seal("b"), c = p.host.channel.seal("c");
        REQUIRE(!p.viewer.channel.open(b));                       // out of order
        REQUIRE(p.viewer.channel.open(a));
        REQUIRE(!p.viewer.channel.open(a));                       // again
        REQUIRE(!p.viewer.channel.open(c));                       // b went missing
        for (std::size_t i = 0; i < b.size(); ++i) {
            std::string bad = b;
            bad[i] = char(bad[i] ^ 1);
            REQUIRE(!p.viewer.channel.open(bad));
        }
        REQUIRE(!p.host.channel.open(a));                         // its own words sent back
        REQUIRE(p.viewer.channel.open(b));                        // none of that moved the counter
    }

    void messagesReadBack()
    {
        using M = Messages;
        const std::string data(1000, 'd');
        M::Welcome w{Scope::Control, true, 90, 1, "test", {{"One", 1920, 1080, true}, {"Two", 800, 600, false}}};
        const std::vector<Wire::Any> all{M::Ready{{Codec::H264, Codec::Tiles}, 30}, InputEvent::move(1, 0.25, 0.75), InputEvent::press(MouseButton::Middle, true),
            InputEvent::scroll(-1.5, 3), InputEvent::key(0x04, true), InputEvent::type("grüß"), M::Ack{7}, M::NeedKey{}, M::Select{2}, M::Ping{99},
            M::PlayMacro{"{}"}, M::StopMacro{}, w, M::Video{5, Codec::H264, true, 1920, 1080, 123, 1000, 0, data}, M::Pong{99}, M::Notice{"view-only"},
            M::MacroState{true, false, 1, 2, ""}, M::Bye{"expired"}};
        for (std::size_t i = 0; i < all.size(); ++i) {
            const std::string bytes = Wire::encode(all[i]);
            const auto back = Wire::decode(bytes);
            REQUIRE_MESSAGE(back, "message " << i);
            UPDRAFT_COMPARE(back->index(), all[i].index());
            UPDRAFT_COMPARE(Wire::encode(*back), bytes);
            REQUIRE_MESSAGE((!Wire::decode(bytes + "x") || std::holds_alternative<M::Video>(all[i])), "message " << i);
            for (std::size_t n = 0; n < std::min<std::size_t>(bytes.size(), 40); ++n)
                if (!std::holds_alternative<M::Video>(all[i])) REQUIRE(!Wire::decode(bytes.substr(0, n)));
        }
        M::Video past{5, Codec::Tiles, true, 100, 100, 0, 999, 0, data};
        REQUIRE(!Wire::decode(Wire::encode(past)));               // more data than the packet has
        past = {5, Codec::Tiles, true, 60000, 100, 0, 1000, 0, data};
        REQUIRE(!Wire::decode(Wire::encode(past)));
    }

    void tilesAreLosslessAndSmall()
    {
        TilesEncoder enc;
        TilesDecoder dec;
        std::string err;
        for (int i = 0; i < 6; ++i) {
            const auto now = TestDesktop::pattern(1000, 700, i, 0);
            const auto p = enc.encode(frameOf(now, i ? TestDesktop::changed(1000, 700, i) : std::vector<Rect>{}), false, &err);
            REQUIRE_MESSAGE(p, err);
            UPDRAFT_COMPARE(p->key, i == 0);
            const ImagePtr shown = dec.decode(*p, &err);
            REQUIRE_MESSAGE(shown, err);
            REQUIRE(samePixels(*shown, *now));
        }
        const auto same = enc.encode(frameOf(TestDesktop::pattern(1000, 700, 5, 0)), false, &err);
        REQUIRE((same && same->data.empty()));
        auto dot = TestDesktop::pattern(1000, 700, 5, 0);
        dot->data()[0] ^= 0xFF;
        UPDRAFT_COMPARE(enc.encode(frameOf(dot), false, &err)->data.size() < 9000, true);   // one tile
        const auto small = enc.encode(frameOf(TestDesktop::pattern(130, 65, 0, 0)), false, &err);   // another size
        REQUIRE((small->key && samePixels(*dec.decode(*small, &err), *TestDesktop::pattern(130, 65, 0, 0))));
        TilesDecoder fresh;
        Packet notKey = *small;
        notKey.key = false;
        REQUIRE(!fresh.decode(notKey, &err));
    }

    // The system's own codec, on made-up pictures. A platform without one is a tiles-only platform, said out loud.
    void systemCodecDecodesWhatItEncodes()
    {
        const auto enc = Codecs::encoder(Codec::H264);
        const auto dec = Codecs::decoder(Codec::H264);
        if (!enc || !dec) UPDRAFT_SKIP("this platform offers no H.264 here");
        std::string err;
        enc->configure({20'000'000, 60});
        ImagePtr shown;
        for (int i = 0; i < 8; ++i) {
            const auto p = enc->encode(frameOf(TestDesktop::pattern(1280, 720, i, 0)), i == 5, &err);
            REQUIRE_MESSAGE(p, err);
            if (p->data.empty()) continue;
            if (i == 0 || i == 5) REQUIRE(p->key);
            shown = dec->decode(*p, &err);
            REQUIRE_MESSAGE(shown, err);
        }
        UPDRAFT_COMPARE(shown->width(), 1280);
        const auto want = TestDesktop::pattern(1280, 720, 7, 0);
        std::int64_t off = 0;
        for (int y = 0; y < 720; y += 7)
            for (int x = 0; x < 1280 * 4; ++x) if (x % 4 != 3) off += std::abs(int(shown->pixels()[y * shown->stride() + x]) - int(want->pixels()[y * want->stride() + x]));
        REQUIRE_MESSAGE(off / (103 * 1280 * 3) < 20, "mean error " << off / (103 * 1280 * 3));
        Packet junk{Codec::H264, true, 1280, 720, std::string("\0\0\0\1\x65garbage", 12)};
        REQUIRE(!Codecs::decoder(Codec::H264)->decode(junk, &err));
    }

    void keysMapBothWays()
    {
        std::set<int> mac, scan, evdev;
        for (const std::uint16_t u : fleet::Keys::all()) {
            REQUIRE_MESSAGE((KeyMap::macKey(u) && KeyMap::windowsScan(u) && KeyMap::evdev(u)), fleet::Keys::name(u));
            UPDRAFT_COMPARE(*KeyMap::fromMac(*KeyMap::macKey(u)), u);
            UPDRAFT_COMPARE(*KeyMap::fromWindowsScan(*KeyMap::windowsScan(u)), u);
            UPDRAFT_COMPARE(*KeyMap::fromEvdev(*KeyMap::evdev(u)), u);
            REQUIRE((mac.insert(*KeyMap::macKey(u)).second && scan.insert(*KeyMap::windowsScan(u)).second && evdev.insert(*KeyMap::evdev(u)).second));
        }
        UPDRAFT_COMPARE(int(*KeyMap::evdev(0x04)), 30);
        UPDRAFT_COMPARE(int(*KeyMap::windowsScan(0x50)), 0x14B);
        UPDRAFT_COMPARE(int(*KeyMap::macKey(0x28)), 36);
        REQUIRE(!KeyMap::evdev(0x99));
    }

    void pacerStepsDownWhenAnswersComeLate()
    {
        const auto run = [](Pacer &p, Clock::time_point &now, std::uint32_t &frame, int frames, int roundTrip) {
            std::deque<std::pair<Clock::time_point, std::uint32_t>> due;
            for (int i = 0; i < frames * 17; ++i, now += milliseconds(1)) {
                while (!due.empty() && due.front().first <= now) { p.acknowledged(due.front().second, now); due.pop_front(); }
                p.check(now);
                if (!p.maySend(now)) continue;
                p.began(now);
                p.sent(++frame, now);
                due.push_back({now + milliseconds(roundTrip), frame});
            }
            while (!due.empty()) { p.acknowledged(due.front().second, due.front().first); due.pop_front(); }
        };
        Pacer p(60, true);
        auto now = Clock::now();
        std::uint32_t frame = 0;
        const auto best = p.quality();
        run(p, now, frame, 120, 15);
        REQUIRE(p.quality() == best);
        run(p, now, frame, 60, 200);
        REQUIRE(p.quality().bitrate < best.bitrate);
        UPDRAFT_COMPARE(p.quality().scale, 1.0);                  // the picture only gets smaller after that
        run(p, now, frame, 600, 900);
        UPDRAFT_COMPARE(p.quality().fps, 15);
        UPDRAFT_COMPARE(p.quality().scale, 0.5);
        run(p, now, frame, 6000, 15);
        REQUIRE(p.quality() == best);
        Pacer lossless(30, false);
        UPDRAFT_COMPARE(lossless.quality().fps, 30);
        lossless.sent(1, now);
        lossless.sent(2, now);
        REQUIRE(!lossless.maySend(now + milliseconds(500)));      // two on their way are enough
    }

    void timelineIsExactAndReleasesEverything()
    {
        const auto m = macro(R"([{"move":[0.5,0.5],"ms":80},{"click":"left","count":2},{"press":"shift"},{"key":"ctrl+shift+p"},{"release":"shift"},
            {"text":"aé\n"},{"drag":[[0,0],[1,1]],"ms":40},{"scroll":[1,-2]},{"wait":70}])");
        const auto t = MacroTimeline::expand(m);
        HeldInput held;
        int last = 0;
        std::string typed;
        for (const auto &e : t) {
            REQUIRE(e.atMs >= last);
            last = e.atMs;
            held.note(e.event);
            typed += e.event.text;
            REQUIRE(e.atMs <= m.durationMs());
        }
        REQUIRE(held.empty());
        UPDRAFT_COMPARE(typed, std::string("aé"));                // the new line is the Enter key
        UPDRAFT_COMPARE(t.front().atMs, 80);                      // from an unknown place it arrives at the end
        int shifts = 0;
        for (const auto &e : t) shifts += e.event.kind == Kind::Key && e.event.usage == fleet::Keys::kShift;
        UPDRAFT_COMPARE(shifts, 2);                               // the combination leaves the held key alone
        const auto from = MacroTimeline::expand(m, MacroTimeline::Point{0, 0});
        UPDRAFT_COMPARE(from.front().atMs, 8);
        UPDRAFT_COMPARE(from.front().event.x, 0.05);
    }

    void playerKeepsTime()
    {
        TestDesktop d;
        std::string err;
        d.open(Scope::Control, &err);
        const auto m = macro(R"([{"key":"a"},{"wait":100},{"key":"b"},{"wait":60}])", R"("repeat":2,)");
        const auto start = Clock::now();
        const auto r = MacroPlayer(d).play(m);
        const auto took = Clock::now() - start;
        UPDRAFT_COMPARE(r.reason, std::string("done"));
        UPDRAFT_COMPARE(r.steps, 8);
        UPDRAFT_COMPARE(r.keys, 4);
        const auto in = d.injected();
        UPDRAFT_COMPARE(in.size(), std::size_t(8));
        // the third piece (b goes down) is due 150 ms in: never early, and late only by the machine's own delays
        const auto at = in[2].at - start;
        REQUIRE(at >= milliseconds(150));
        REQUIRE(at < milliseconds(230));
        REQUIRE(took >= milliseconds(m.durationMs()));
    }

    void everyEndLetsGo()
    {
        const auto m = macro(R"([{"press":"shift"},{"wait":5000},{"release":"shift"}])");
        const auto play = [&](TestDesktop &d, const std::function<void(MacroPlayer &)> &meanwhile) {
            std::string err;
            d.open(Scope::Control, &err);
            MacroPlayer p(d);
            p.setPauseLimit(milliseconds(150));
            auto done = std::async(std::launch::async, [&] { return p.play(m); });
            REQUIRE(test::Wait::until([&] { return !d.injected().empty() || done.wait_for(milliseconds(0)) == std::future_status::ready; }));
            meanwhile(p);
            const auto r = done.get();
            REQUIRE(d.holdsNothing());
            return r;
        };
        TestDesktop a, b, c, e;
        UPDRAFT_COMPARE(play(a, [](MacroPlayer &p) { p.stop("ended-here"); }).reason, std::string("ended-here"));
        UPDRAFT_COMPARE(play(b, [&](MacroPlayer &) { b.setSession(SessionState::Locked); }).reason, std::string("locked"));
        UPDRAFT_COMPARE(play(c, [&](MacroPlayer &) { std::this_thread::sleep_for(milliseconds(350)); c.useLocally(); }).reason, std::string("interrupted"));
        e.refuseInput(true);
        const auto r = play(e, [](MacroPlayer &) {});
        UPDRAFT_COMPARE(r.reason, std::string("input"));
        UPDRAFT_COMPARE(r.steps, 0);
    }

    void continueGoesOnWhereItStopped()
    {
        std::string err;
        TestDesktop d2;
        d2.open(Scope::Control, &err);
        std::atomic<bool> isPaused{false};
        MacroPlayer q(d2, [&](const MacroPlayer::Progress &s) { isPaused = s.paused; });
        q.setPauseLimit(std::chrono::seconds(10));
        auto second = std::async(std::launch::async, [&] { return q.play(macro(R"([{"press":"shift"},{"wait":700},{"key":"a"},{"release":"shift"}])")); });
        std::this_thread::sleep_for(milliseconds(400));
        d2.useLocally();
        REQUIRE(test::Wait::until([&] { return isPaused.load(); }));
        std::this_thread::sleep_for(milliseconds(50));
        q.resume();
        UPDRAFT_COMPARE(second.get().reason, std::string("done"));
        int downs = 0;
        for (const auto &i : d2.injected()) downs += i.event.kind == Kind::Key && i.event.usage == fleet::Keys::kShift && i.event.down;
        UPDRAFT_COMPARE(downs, 2);                                // held again after the pause
        REQUIRE(d2.holdsNothing());
    }

    // A macro sent as a command ends at the owner's limit, whether it plays or waits for the person.
    void aRunEndsAtItsLimit()
    {
        for (const bool paused : {false, true}) {
            TestDesktop d;
            std::promise<MacroPlayer::Progress> done;
            const auto start = Clock::now();
            MacroRun run(d, macro(R"([{"press":"shift"},{"wait":60000},{"release":"shift"}])"), milliseconds(700), {}, [&](const auto &p) { done.set_value(p); });
            run.start();
            if (paused) { std::this_thread::sleep_for(milliseconds(400)); d.useLocally(); }
            auto f = done.get_future();
            REQUIRE(f.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
            UPDRAFT_COMPARE(f.get().reason, std::string("expired"));
            REQUIRE(Clock::now() - start < milliseconds(3000));
            REQUIRE(d.holdsNothing());
        }
    }

    void noStepAfterALock()
    {
        TestDesktop d;
        std::string err;
        d.open(Scope::Control, &err);
        const auto m = macro(R"([{"text":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}])");
        MacroPlayer p(d);
        auto done = std::async(std::launch::async, [&] { return p.play(m); });
        REQUIRE(test::Wait::until([&] { return d.injected().size() > 5; }));
        d.setSession(SessionState::Locked);
        const std::size_t then = d.injected().size();
        UPDRAFT_COMPARE(done.get().reason, std::string("locked"));
        REQUIRE(d.injected().size() <= then + 1);
    }

    void whatIsNotLetGoStaysToBeLetGo()
    {
        HeldInput h;
        h.note(InputEvent::key(0x04, true));
        h.note(InputEvent::press(MouseButton::Left, true));
        int asked = 0;
        h.release([&](const InputEvent &e) { ++asked; REQUIRE(!e.down); return e.kind == Kind::Button; });
        UPDRAFT_COMPARE(asked, 2);
        const auto left = h.takeReleases();
        UPDRAFT_COMPARE(left.size(), std::size_t(1));
        UPDRAFT_COMPARE(int(left[0].usage), 0x04);
    }

    void recorderWritesWhatAPersonWould()
    {
        auto t = Clock::now();
        const auto after = [&t](int ms) { return t += milliseconds(ms); };
        MacroRecorder r;
        r.add(InputEvent::move(0, 0.1, 0.1), t);
        r.add(InputEvent::move(0, 0.5, 0.25), after(10));
        for (int i = 0; i < 2; ++i) {
            r.add(InputEvent::press(MouseButton::Left, true), after(60));
            r.add(InputEvent::press(MouseButton::Left, false), after(40));
        }
        r.add(InputEvent::key(fleet::Keys::kCtrl, true), after(200));
        r.add(InputEvent::key(0x06, true), after(20));
        r.add(InputEvent::key(0x06, true), after(5));             // the viewer's auto-repeat
        r.add(InputEvent::key(0x06, false), after(20));
        r.add(InputEvent::key(fleet::Keys::kCtrl, false), after(20));
        r.add(InputEvent::press(MouseButton::Left, true), after(10));
        r.add(InputEvent::move(0, 0.75, 0.5), after(100));
        r.add(InputEvent::press(MouseButton::Left, false), after(100));
        r.add(InputEvent::scroll(0, 1), after(10));
        r.add(InputEvent::scroll(0, 2), after(10));
        const std::string got = recorded(r);
        UPDRAFT_COMPARE(got, std::string(R"([{"move":[0.5,0.25]},{"click":"left","count":2},{"wait":200},{"key":"ctrl+c"},{"drag":[[0.5,0.25],[0.75,0.5]],"ms":200},{"scroll":[0,3]}])"));

        MacroRecorder held;                                        // shift around a click stays a press and a release
        held.add(InputEvent::key(fleet::Keys::kShift, true), t);
        held.add(InputEvent::press(MouseButton::Left, true), after(10));
        held.add(InputEvent::press(MouseButton::Left, false), after(10));
        held.add(InputEvent::key(0x04, true), after(10));
        const auto m = held.finish("x");                            // still held at the end
        std::string why;
        REQUIRE_MESSAGE(fleet::Macro::parse(fleet::Macro::pretty(*m), &why), why << fleet::Macro::pretty(*m));
        REQUIRE(m->steps.front().kind == fleet::MacroStep::Kind::Press);
        REQUIRE(!MacroRecorder().finish("empty"));
    }

    void scaledPicturesKeepTheirColours()
    {
        Picture p(8, 8);
        for (int i = 0; i < 64; ++i) std::memcpy(p.data() + i * 4, "\x10\x20\x30\xFF", 4);
        const auto half = Picture::scaled(p, 5, 3);
        for (int i = 0; i < 15; ++i) UPDRAFT_COMPARE(std::memcmp(half->pixels() + i * 4, "\x10\x20\x30\xFF", 4), 0);
    }
};

UPDRAFT_CASE(TstDesk, bothSidesAgreeAndShowTheSameCode)
UPDRAFT_CASE(TstDesk, replayReorderDropAndTamperingAreRefused)
UPDRAFT_CASE(TstDesk, messagesReadBack)
UPDRAFT_CASE(TstDesk, tilesAreLosslessAndSmall)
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
