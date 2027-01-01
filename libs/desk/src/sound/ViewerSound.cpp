#include "updraft/desk/ViewerSound.h"

#include "DeviceJobs.h"
#include "updraft/sound/EchoFilter.h"
#include "updraft/sound/SoundDevices.h"
#include "updraft/sound/SoundPlayer.h"
#include "updraft/sound/SoundSender.h"
#include "updraft/sound/SoundStream.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <utility>

namespace updraft::desk
{

using M = Messages;
using sound::SoundKind;

struct ViewerSound::Parts
{
    struct Line
    {
        State state;
        bool wanted = false;
        bool muted = false;
        double volume = 1;
    };

    explicit Parts(Options options)
        : opt(std::move(options))
    {}

    static std::size_t index(SoundLine line) { return std::size_t(line); }

    static bool heardHere(SoundLine line) { return line != SoundLine::Voice; }

    // The jobs' thread.
    sound::SoundDevices& devices();
    void look();
    void matchOutput(bool again);     // opens or closes the loudspeaker, as the lines need it
    void matchMicrophone(bool again); // likewise
    void closeMicrophone();
    void failed(SoundLine line, const std::string& why);

    void matchSoon(SoundLine line, bool other = false);      // other: another device than before
    void playMix(std::int16_t* samples, std::size_t frames); // the loudspeaker's thread

    Options opt;
    std::array<sound::SoundPlayer, 2> players{ sound::SoundPlayer(2), sound::SoundPlayer(2) }; // Machine, Room

    std::shared_ptr<sound::SoundDevices> system; // the jobs' thread, as the next
    std::unique_ptr<sound::SoundStream> output;
    std::unique_ptr<sound::SoundStream> microphone;
    std::atomic<std::uint32_t> number{ 0 }; // goes on over a mute

    sound::EchoFilter echo
    {
        { 1, true, 1 }
    };
    mutable std::mutex lock; // the rest
    std::shared_ptr<sound::SoundSender> sender;
    std::array<Line, kSoundLines> lines;
    std::string hearOn;
    std::string speakInto;
    M::SoundOffer offer;
    std::vector<sound::SoundDevice> speakers;
    std::vector<sound::SoundDevice> microphones;
    std::array<bool, 2> coming{}; // a job for the loudspeaker, and for the microphone
    std::array<bool, 2> again{};  // it has to open another one
    DeviceJobs jobs;
};

sound::SoundDevices& ViewerSound::Parts::devices()
{
    if (!system)
    {
        system = opt.devices ? opt.devices() : std::shared_ptr<sound::SoundDevices>(sound::SoundDevices::here());
    }

    return *system;
}

void ViewerSound::Parts::look()
{
    auto plays = devices().list(SoundKind::Play);
    auto hears = devices().list(SoundKind::Listen);
    {
        const std::lock_guard guard(lock);

        speakers = std::move(plays);
        microphones = std::move(hears);
    }

    opt.changed();
}

// Both lines come out of one stream: the filter has to know all that is played here.
void ViewerSound::Parts::playMix(std::int16_t* samples, std::size_t frames)
{
    constexpr std::size_t kPiece = 480;
    std::array<std::int16_t, kPiece * 2> one{};
    for (std::size_t at = 0; at < frames; at += kPiece)
    {
        const std::size_t n = std::min(kPiece, frames - at);
        std::int16_t* out = samples + at * 2;

        players[0].fill(out, n);
        players[1].fill(one.data(), n);

        for (std::size_t i = 0; i < n * 2; ++i)
        {
            out[i] = std::int16_t(std::clamp(int(out[i]) + one[i], -32768, 32767));
        }
    }

    echo.played(samples, frames, 2);
}

void ViewerSound::Parts::matchOutput(bool again)
{
    bool want = false;
    std::string device;

    {
        const std::lock_guard guard(lock);

        want = lines[0].wanted || lines[1].wanted;
        device = hearOn;
    }

    if (!want || again)
    {
        output.reset();
    }

    if (!want || output)
    {
        return;
    }

    const auto fill = [this](std::int16_t* samples, std::size_t frames)
    {
        playMix(samples, frames);
    };

    std::string why;

    output = devices().play(device, 2, fill, &why);

    if (!output)
    {
        failed(SoundLine::Machine, why);
        failed(SoundLine::Room, why);
    }
}

void ViewerSound::Parts::closeMicrophone()
{
    microphone.reset();

    std::shared_ptr<sound::SoundSender> last;
    const std::lock_guard guard(lock);

    last.swap(sender);
}

void ViewerSound::Parts::matchMicrophone(bool again)
{
    bool want = false;
    double volume = 1;
    std::string device;

    {
        const std::lock_guard guard(lock);
        const Line& mine = lines[index(SoundLine::Voice)];

        want = mine.wanted && !mine.muted && mine.state.step == SoundStep::On;
        volume = mine.volume;
        device = speakInto;
    }

    if (!want || again)
    {
        closeMicrophone();
    }

    if (!want || microphone)
    {
        return;
    }

    const auto send = [this](std::uint32_t, std::string packet)
    {
        if (!opt.soundFits())
        {
            return;
        }

        opt.send(M::Sound
        {
            SoundLine::Voice,
            number++,
            std::move(packet)
        });
    };

    const auto fresh =
        std::make_shared<sound::SoundSender>(sound::SoundPacker::Options
        {
            1,
            true,
            32'000
        }, send, &echo);

    fresh->gain().setVolume(volume);

    const auto take = [to = fresh.get()](const std::int16_t* samples, std::size_t frames)
    {
        to->take(samples, frames);
    };

    {
        const std::lock_guard guard(lock);

        sender = fresh;
    }

    std::string why;

    microphone = devices().take(SoundKind::Listen, device, 1, take, &why);

    if (!microphone)
    {
        closeMicrophone();
        failed(SoundLine::Voice, why);
    }
}

// It doesn't work here, so the machine need not go on either.
void ViewerSound::Parts::failed(SoundLine line, const std::string& why)
{
    {
        const std::lock_guard guard(lock);
        Line& l = lines[index(line)];

        if (!std::exchange(l.wanted, false))
        {
            return;
        }

        l.state = { SoundStep::Off, "my-" + (why.empty() ? std::string("no-device") : why) };
    }

    opt.send(M::SoundWish
    {
        line,
        false,
        {}
    });
    opt.changed();
}

void ViewerSound::Parts::matchSoon(SoundLine line, bool other)
{
    const std::size_t which = heardHere(line) ? 0 : 1;

    {
        const std::lock_guard guard(lock);

        again[which] = again[which] || other;

        if (std::exchange(coming[which], true))
        {
            return;
        }
    }

    const auto work = [this, which]
    {
        bool reopen = false;

        {
            const std::lock_guard guard(lock);

            coming[which] = false;
            reopen = std::exchange(again[which], false);
        }

        if (which == 0)
        {
            matchOutput(reopen);
        }
        else
        {
            matchMicrophone(reopen);
        }
    };

    jobs.add(work);
}

ViewerSound::ViewerSound(Options options)
    : d(std::make_unique<Parts>(std::move(options)))
{}

ViewerSound::~ViewerSound()
{
    stop();
}

void ViewerSound::stop()
{
    d->jobs.stop();
    d->output.reset();
    d->closeMicrophone();
}

void ViewerSound::turn(SoundLine line, bool on, const std::string& device)
{
    {
        const std::lock_guard guard(d->lock);
        Parts::Line& l = d->lines[Parts::index(line)];

        l.wanted = on;

        if (!on)
        {
            l.state = {};
        }
        else if (l.state.step == SoundStep::Off)
        {
            l.state =
            {
                SoundStep::Asking,
                {}
            };
        }
    }

    if (Parts::heardHere(line) && !on)
    {
        d->players[Parts::index(line)].clear();
    }

    d->opt.send(M::SoundWish
    {
        line,
        on,
        device
    });
    d->matchSoon(line);
    d->opt.changed();
}

void ViewerSound::hearOn(const std::string& device)
{
    {
        const std::lock_guard guard(d->lock);

        if (std::exchange(d->hearOn, device) == device)
        {
            return;
        }
    }

    d->matchSoon(SoundLine::Machine, true);
}

void ViewerSound::speakInto(const std::string& device)
{
    {
        const std::lock_guard guard(d->lock);

        if (std::exchange(d->speakInto, device) == device)
        {
            return;
        }
    }

    d->matchSoon(SoundLine::Voice, true);
}

void ViewerSound::mute(SoundLine line, bool on)
{
    {
        const std::lock_guard guard(d->lock);

        d->lines[Parts::index(line)].muted = on;
    }

    if (Parts::heardHere(line))
    {
        d->players[Parts::index(line)].gain().setMuted(on);
    }
    else
    {
        d->matchSoon(line);
    }
}

void ViewerSound::setVolume(SoundLine line, double volume)
{
    if (Parts::heardHere(line))
    {
        return d->players[Parts::index(line)].gain().setVolume(volume);
    }

    const std::lock_guard guard(d->lock);

    d->lines[Parts::index(line)].volume = volume;

    if (d->sender)
    {
        d->sender->gain().setVolume(volume);
    }
}

void ViewerSound::lookForDevices()
{
    const auto work = [this]
    {
        d->look();
    };

    d->jobs.add(work);
}

ViewerSound::State ViewerSound::state(SoundLine line) const
{
    const std::lock_guard guard(d->lock);

    return d->lines[Parts::index(line)].state;
}

double ViewerSound::level(SoundLine line) const
{
    if (state(line).step != SoundStep::On)
    {
        return 0;
    }

    if (Parts::heardHere(line))
    {
        return d->players[Parts::index(line)].level();
    }

    const std::lock_guard guard(d->lock);

    return d->sender ? d->sender->level() : 0;
}

M::SoundOffer ViewerSound::offer() const
{
    const std::lock_guard guard(d->lock);

    return d->offer;
}

std::vector<sound::SoundDevice> ViewerSound::speakers() const
{
    const std::lock_guard guard(d->lock);

    return d->speakers;
}

std::vector<sound::SoundDevice> ViewerSound::microphones() const
{
    const std::lock_guard guard(d->lock);

    return d->microphones;
}

void ViewerSound::on(const M::SoundOffer& m)
{
    {
        const std::lock_guard guard(d->lock);

        d->offer = m;
    }

    d->opt.changed();
}

// What the machine says counts only for a line that is wanted here: it can't turn one on by itself.
void ViewerSound::on(const M::SoundState& m)
{
    {
        const std::lock_guard guard(d->lock);
        Parts::Line& l = d->lines[Parts::index(m.line)];

        if (!l.wanted || (m.step == SoundStep::Off && m.why.empty()))
        {
            return; // without a reason it is the answer to an earlier wish
        }

        l.state = { m.step, m.why };
        l.wanted = m.step != SoundStep::Off;
    }

    d->matchSoon(m.line);
    d->opt.changed();
}

void ViewerSound::on(const M::Sound& m)
{
    {
        const std::lock_guard guard(d->lock);

        if (!Parts::heardHere(m.line) || d->lines[Parts::index(m.line)].state.step != SoundStep::On)
        {
            return;
        }
    }

    d->players[Parts::index(m.line)].push(m.number, m.data);
}

} // namespace updraft::desk
