// Sound without a device: packets that come late or never, volume, and that nobody hears their own voice again.
#include "support/Random.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/sound/EchoFilter.h"
#include "updraft/sound/JitterBuffer.h"
#include "updraft/sound/SoundFormat.h"
#include "updraft/sound/SoundGain.h"
#include "updraft/sound/SoundLevel.h"
#include "updraft/sound/SoundPacker.h"
#include "updraft/sound/SoundPlayer.h"
#include "updraft/sound/SoundSender.h"
#include "updraft/sound/TestSoundDevices.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <numbers>

using namespace updraft;
using namespace updraft::sound;

class TstSound
{
    using Samples = std::vector<std::int16_t>;

    static constexpr std::size_t kFrame = SoundFormat::kFrame;

    static Samples tone(double hertz, std::size_t packets, int channels = 1, double volume = 0.5, std::size_t from = 0)
    {
        Samples out;

        for (std::size_t i = 0; i < packets * kFrame; ++i)
        {
            const double at = 2 * std::numbers::pi * hertz * double(from * kFrame + i) / SoundFormat::kRate;

            out.insert(out.end(), std::size_t(channels), std::int16_t(volume * 32767 * std::sin(at)));
        }

        return out;
    }

    static std::vector<std::string> packed(const Samples& samples, const SoundPacker::Options& options)
    {
        SoundPacker packer(options);
        std::vector<std::string> out;

        const auto keep = [&](std::string p)
        {
            out.push_back(std::move(p));
        };

        REQUIRE(packer.good());
        packer.add(samples.data(), samples.size() / std::size_t(options.channels), {}, keep);
        return out;
    }

    static std::string pulls(JitterBuffer& b, int n)
    {
        std::string out;

        for (int i = 0; i < n; ++i)
        {
            const auto next = b.pull();

            out += next.what == JitterBuffer::What::Packet ? next.data
                   : next.what == JitterBuffer::What::Lost ? "?"
                                                           : "-";
        }

        return out;
    }

public:
    void packetsArePlayedInOrderAndLateOnesLeftOut()
    {
        JitterBuffer b;

        b.push(1, "b");
        b.push(0, "a");
        UPDRAFT_COMPARE(pulls(b, 2), std::string("--")); // a few wait first
        b.push(2, "c");
        UPDRAFT_COMPARE(pulls(b, 2), std::string("ab"));
        b.push(4, "e");
        UPDRAFT_COMPARE(pulls(b, 3), std::string("c?e"));
        b.push(3, "d"); // too late
        UPDRAFT_COMPARE(pulls(b, 1), std::string("-"));
        UPDRAFT_COMPARE(b.target(), JitterBuffer::kFewest + 1); // it ran dry, so more wait now

        for (std::uint32_t i = 5; i < 9; ++i)
        {
            b.push(i, "x");
        }

        UPDRAFT_COMPARE(pulls(b, 4), std::string("xxxx"));
        b.push(40, "y"); // a long gap isn't filled, but jumped over
        UPDRAFT_COMPARE(pulls(b, 1), std::string("y"));
        b.push(5'000'000, "z"); // another count
        b.push(5'000'001, "z");
        UPDRAFT_COMPARE(pulls(b, 1), std::string("-"));
        b.clear();
        UPDRAFT_COMPARE(b.waiting(), std::size_t(0));
    }

    // All of it at once after the network stood still: the delay goes back to what it was.
    void theDelayDoesNotGrow()
    {
        JitterBuffer b;

        for (std::uint32_t i = 0; i < 3; ++i)
        {
            b.push(i, "a");
        }

        pulls(b, 1);

        for (std::uint32_t i = 3; i < 200; ++i)
        {
            b.push(i, "a");
        }

        REQUIRE(b.waiting() <= JitterBuffer::kMost + JitterBuffer::kSpare);

        for (std::uint32_t i = 200; i < 300; ++i)
        {
            b.push(i, "a");
            pulls(b, 1);
        }

        REQUIRE(b.waiting() <= b.target() + JitterBuffer::kSpare);

        test::Random rng(0x50);
        for (int i = 0; i < 20'000; ++i) // whatever numbers come
        {
            b.push(rng.bounded(3u) ? std::uint32_t(300 + i) : std::uint32_t(rng.bounded(0xFFFFFFFFu)), "a");

            if (rng.bounded(2u))
            {
                b.pull();
            }

            REQUIRE(b.waiting() <= JitterBuffer::kMost + JitterBuffer::kSpare);
        }
    }

    void soundGoesThrough()
    {
        for (const int channels : { 1, 2 })
        {
            const auto packets =
                packed(tone(440, 50, channels), { channels, channels == 1, channels == 1 ? 32'000 : 96'000 });
            SoundPlayer player(channels);

            UPDRAFT_COMPARE(packets.size(), std::size_t(50));

            for (std::size_t i = 0; i < packets.size(); ++i)
            {
                REQUIRE(packets[i].size() <= SoundPacker::kLargest);

                if (i != 20) // one gets lost
                {
                    player.push(std::uint32_t(i), packets[i]);
                }
            }

            Samples out(20 * kFrame * std::size_t(channels));

            player.fill(out.data(), 5 * kFrame);
            player.fill(out.data(), 20 * kFrame);

            Samples first;

            for (std::size_t i = 0; i < out.size(); i += std::size_t(channels))
            {
                first.push_back(out[i]);
            }

            REQUIRE(TestSoundDevices::amount(first, 440) > 0.35);
            REQUIRE(TestSoundDevices::amount(first, 1000) < 0.05);
            REQUIRE(player.level() > 0.3);
            player.gain().setMuted(true);
            player.fill(out.data(), kFrame);
            REQUIRE(std::ranges::count(out.begin(), out.begin() + std::ptrdiff_t(kFrame), 0) == std::ptrdiff_t(kFrame));
        }
    }

    // What comes over the network can be anything; it is never read beyond its end, and never a loud noise for long.
    void packetsCanBeAnything()
    {
        test::Random rng(0x0F05);
        const auto good = packed(tone(300, 10), { 1, true, 32'000 });
        SoundPlayer player(1);
        Samples out(kFrame);
        for (std::uint32_t i = 0; i < 3000; ++i)
        {
            std::string packet = good[i % good.size()];

            for (std::uint32_t n = rng.bounded(4u); n > 0 && !packet.empty(); --n)
            {
                packet[rng.bounded(std::uint32_t(packet.size()))] = char(rng.bounded(256u));
            }

            packet.resize(rng.bounded(5u) ? packet.size() : rng.bounded(1400u));
            player.push(i, std::move(packet));
            player.fill(out.data(), kFrame);
        }
    }

    void volumeAndLevel()
    {
        SoundGain gain;
        Samples s{ 100, -20000, 32767, -32768 };

        gain.setVolume(2);
        gain.apply(s.data(), s.size());
        UPDRAFT_COMPARE(s, (Samples{ 200, -32768, 32767, -32768 }));
        gain.setVolume(0.5);
        gain.apply(s.data(), s.size());
        UPDRAFT_COMPARE(s[0], std::int16_t(100));
        gain.setVolume(100);
        UPDRAFT_COMPARE(gain.volume(), SoundGain::kMost);
        gain.setVolume(-1);
        UPDRAFT_COMPARE(gain.volume(), 0.0);
        gain.setVolume(std::numeric_limits<double>::quiet_NaN());
        UPDRAFT_COMPARE(gain.volume(), 0.0);

        SoundLevel level;
        const Samples loud(10, -32768);
        const Samples none(10, 0);

        level.heard(loud.data(), loud.size());
        UPDRAFT_COMPARE(level.now(), 1.0);

        for (int i = 0; i < 40; ++i)
        {
            level.heard(none.data(), none.size());
        }

        REQUIRE(level.now() < 0.01);
    }

    // A voice from afar comes out of the loudspeaker and back in: what goes back has next to nothing of it, and all of
    // what else there is to hear.
    void nobodyHearsThemselvesAgain()
    {
        for (const bool tap : { true, false })
        {
            const SoundKind kind = tap ? SoundKind::Tap : SoundKind::Listen;
            const int channels = tap ? 2 : 1;
            test::Random rng(0xEC0);
            TestSoundDevices devices;
            EchoFilter filter({ channels, !tap, tap ? 2u : 1u });
            std::string why;
            double inEnergy = 0;
            double outEnergy = 0;
            Samples back;
            Samples rest;
            int packets = 0;

            const auto voice = [&](std::int16_t* out, std::size_t frames) // noise, as speech has all tones
            {
                for (std::size_t i = 0; i < frames; ++i)
                {
                    out[i] = std::int16_t(int(rng.bounded(12000u)) - 6000);
                }

                filter.played(out, frames, 1);
            };

            const auto hears = [&](const std::int16_t* in, std::size_t frames)
            {
                rest.insert(rest.end(), in, in + frames * std::size_t(channels));

                if (rest.size() < kFrame * std::size_t(channels))
                {
                    return;
                }

                const bool learnt = ++packets > 250; // five seconds

                for (std::size_t i = 0; learnt && i < rest.size(); ++i)
                {
                    inEnergy += double(rest[i]) * rest[i];
                }

                filter.clean(rest.data());

                for (std::size_t i = 0; learnt && i < rest.size(); ++i)
                {
                    outEnergy += double(rest[i]) * rest[i];
                }

                back = std::exchange(rest, {});
            };

            const auto plays = devices.play("", 1, voice, &why);
            const auto takes = devices.take(kind, "", channels, hears, &why);

            REQUIRE((plays && takes));

            for (int i = 0; i < 800; ++i)
            {
                devices.pump();
            }

            const double quieter = 10 * std::log10(inEnergy / std::max(1.0, outEnergy));

            REQUIRE_MESSAGE(quieter > 15, (tap ? "tap " : "microphone ") << quieter << " dB");
        }
    }

    void withoutAVoiceNothingIsChanged()
    {
        EchoFilter filter({ 2, false, 2 });
        std::vector<Samples> in;
        for (std::size_t i = 0; i < 20; ++i)
        {
            in.push_back(tone(500, 1, 2, 0.4, i));

            Samples s = in.back();

            filter.clean(s.data());

            if (i >= 2)
            {
                REQUIRE(s == in[i - 2]);
            }
        }
    }

    void theSenderDoesNotKeepTheDeviceWaiting()
    {
        TestSoundDevices devices;
        std::mutex lock;
        std::vector<std::uint32_t> numbers;
        std::string why;

        const auto send = [&](std::uint32_t number, std::string)
        {
            const std::lock_guard guard(lock);

            numbers.push_back(number);
        };

        devices.setTone(SoundKind::Listen, 700);

        SoundSender sender({ 1, true, 32'000 }, send);

        const auto take = [&](const std::int16_t* s, std::size_t n)
        {
            sender.take(s, n);
        };

        const auto stream = devices.take(SoundKind::Listen, "headset", 1, take, &why);

        REQUIRE((stream && devices.runs(SoundKind::Listen) && devices.device(SoundKind::Listen) == "headset"));

        for (int i = 0; i < 20; ++i)
        {
            devices.pump();
        }

        const auto all = [&]
        {
            const std::lock_guard guard(lock);

            return numbers.size() == 10 && numbers.back() == 9;
        };

        REQUIRE(test::Wait::until(all));
        REQUIRE(sender.level() > 0.4);
        devices.setProblem(SoundKind::Play, "no-device");
        REQUIRE(!devices.play("", 1, {}, &why));
        UPDRAFT_COMPARE(why, std::string("no-device"));
    }
};

UPDRAFT_CASE(TstSound, packetsArePlayedInOrderAndLateOnesLeftOut)
UPDRAFT_CASE(TstSound, theDelayDoesNotGrow)
UPDRAFT_CASE(TstSound, soundGoesThrough)
UPDRAFT_CASE(TstSound, packetsCanBeAnything)
UPDRAFT_CASE(TstSound, volumeAndLevel)
UPDRAFT_CASE(TstSound, nobodyHearsThemselvesAgain)
UPDRAFT_CASE(TstSound, withoutAVoiceNothingIsChanged)
UPDRAFT_CASE(TstSound, theSenderDoesNotKeepTheDeviceWaiting)
