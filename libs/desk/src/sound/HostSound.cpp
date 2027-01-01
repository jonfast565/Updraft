#include "HostSound.h"

#include "DeviceNames.h"

#include <utility>

namespace updraft::desk
{

using M = Messages;
using sound::SoundKind;

HostSound::HostSound(SoundHost& host, Options options)
    : m_host(host),
      m_opt(std::move(options))
{}

HostSound::~HostSound()
{
    stop();
}

const std::string& HostSound::whyNot(SoundLine line) const
{
    return line == SoundLine::Room ? m_opt.whyNotMicrophone : m_opt.whyNot;
}

void HostSound::begin()
{
    if (!m_opt.whyNot.empty() && !m_opt.whyNotMicrophone.empty())
    {
        return m_host.send(M::SoundOffer
        {
            { m_opt.whyNot, m_opt.whyNotMicrophone, m_opt.whyNot },
            {},
            {}
        }); // no device is even looked at
    }

    const auto tell = [this]
    {
        tellOffer();
    };

    m_jobs.add(tell);
}

sound::SoundDevices& HostSound::devices()
{
    if (!m_devices)
    {
        m_devices = m_opt.devices ? m_opt.devices() : std::shared_ptr<sound::SoundDevices>(sound::SoundDevices::here());
    }

    return *m_devices;
}

void HostSound::tellOffer()
{
    M::SoundOffer offer;

    const auto reason = [this](SoundLine line, SoundKind kind)
    {
        return whyNot(line).empty() ? devices().problem(kind) : whyNot(line);
    };

    offer.whyNot =
    {
        reason(SoundLine::Machine, SoundKind::Tap), reason(SoundLine::Room, SoundKind::Listen),
        reason(SoundLine::Voice, SoundKind::Play)
    };

    if (offer.whyNot[std::size_t(SoundLine::Voice)].empty())
    {
        offer.speakers = DeviceNames::cut(devices().list(SoundKind::Play));
    }

    if (offer.whyNot[std::size_t(SoundLine::Room)].empty())
    {
        offer.microphones = DeviceNames::cut(devices().list(SoundKind::Listen));
    }

    m_host.send(offer);
}

void HostSound::wish(const M::SoundWish& m)
{
    if (!m.on)
    {
        return turnOff(m.line, {});
    }

    if (!whyNot(m.line).empty())
    {
        return m_host.send(M::SoundState
        {
            m.line,
            SoundStep::Off,
            whyNot(m.line)
        });
    }

    const bool room = m.line == SoundLine::Room;
    bool ask = false;
    bool enough = false;

    {
        const std::lock_guard lock(m_lock);
        Line& line = at(m.line);

        if (line.step == SoundStep::Asking || (line.step == SoundStep::On && line.device == m.device))
        {
            return;
        }

        ask = room && line.step == SoundStep::Off; // another microphone, while one is on, needs no question
        enough = ask && m_denials >= kMostDenials;
        line.device = m.device;
        line.granted = false;
        ++line.turn;
    }

    if (enough)
    {
        set(m.line, SoundStep::Off, "mic-denied");
        return;
    }

    set(m.line, SoundStep::Asking);

    if (ask)
    {
        m_host.asksMicrophone(true);
    }
    else
    {
        grant(m.line);
    }
}

void HostSound::answerMicrophone(bool yes)
{
    {
        const std::lock_guard lock(m_lock);

        if (at(SoundLine::Room).step != SoundStep::Asking)
        {
            return; // taken back meanwhile
        }

        m_denials += yes ? 0 : 1;
    }

    if (yes)
    {
        grant(SoundLine::Room);
    }
    else
    {
        set(SoundLine::Room, SoundStep::Off, "mic-denied");
    }
}

void HostSound::endMicrophone()
{
    turnOff(SoundLine::Room, "mic-ended");
}

bool HostSound::set(SoundLine line, SoundStep step, const std::string& why, std::optional<unsigned> turn)
{
    const std::lock_guard order(m_tell);
    const bool on = step == SoundStep::On;
    bool changed = false;

    {
        const std::lock_guard lock(m_lock);
        Line& l = at(line);

        if (m_over || (turn && *turn != l.turn))
        {
            return false;
        }

        l.step = step;
        changed = l.time.on() != on;
        l.time.set(on);
    }

    m_on += changed ? (on ? 1 : -1) : 0;
    m_host.send(M::SoundState
    {
        line,
        step,
        why
    });

    if (changed)
    {
        m_host.sounds(line, on);
    }

    return true;
}

void HostSound::turnOff(SoundLine line, const std::string& why)
{
    SoundStep before;

    {
        const std::lock_guard lock(m_lock);

        before = at(line).step;
        at(line).granted = false;
        ++at(line).turn;

        if (line == SoundLine::Voice)
        {
            m_voice.reset();
        }
    }

    if (before == SoundStep::Off)
    {
        return;
    }

    set(line, SoundStep::Off, why);

    if (line == SoundLine::Room && before == SoundStep::Asking)
    {
        m_host.asksMicrophone(false);
    }

    matchSoon(line);
}

void HostSound::grant(SoundLine line)
{
    {
        const std::lock_guard lock(m_lock);

        at(line).granted = true;
    }

    matchSoon(line);
}

void HostSound::matchSoon(SoundLine line)
{
    {
        const std::lock_guard lock(m_lock);

        if (std::exchange(at(line).coming, true))
        {
            return;
        }
    }

    const auto work = [this, line]
    {
        match(line);
    };

    m_jobs.add(work);
}

void HostSound::match(SoundLine line)
{
    unsigned turn = 0;
    bool open = false;
    std::string device;

    {
        const std::lock_guard lock(m_lock);
        Line& l = at(line);

        l.coming = false;

        turn = l.turn;
        open = !m_over && l.granted && l.step == SoundStep::Asking;
        device = l.device;
    }

    close(line);

    if (!open)
    {
        return;
    }

    const std::string why = line == SoundLine::Voice ? openVoice(device) : openSource(line, device);
    if (!set(line, why.empty() ? SoundStep::On : SoundStep::Off, why, turn))
    {
        close(line); // not wanted any more, and another job does what is
    }
}

void HostSound::close(SoundLine line)
{
    if (line == SoundLine::Voice)
    {
        m_speaker.reset();
        return;
    }

    Source& source = m_sources[std::size_t(line)];

    source.stream.reset();
    source.sender.reset();

    const std::lock_guard lock(m_echoLock);

    source.echo.reset();
}

std::string HostSound::openSource(SoundLine line, const std::string& device)
{
    const bool room = line == SoundLine::Room;
    const int channels = room ? 1 : 2;
    Source& source = m_sources[std::size_t(line)];

    if (room || devices().tapHearsUs())
    {
        const std::lock_guard lock(m_echoLock);

        source.echo = std::make_unique<sound::EchoFilter>(sound::EchoFilter::Options
        {
            channels,
            room,
            room ? 1u : 2u
        });
    }

    const auto send = [this, line](std::uint32_t number, std::string packet)
    {
        if (!m_host.soundFits())
        {
            return;
        }

        m_host.send(M::Sound
        {
            line,
            number,
            std::move(packet)
        });
    };

    source.sender = std::make_unique<sound::SoundSender>(
        sound::SoundPacker::Options
        {
            channels,
            room,
            room ? 32'000 : 96'000
        }, send, source.echo.get());

    const auto take = [sender = source.sender.get()](const std::int16_t* samples, std::size_t frames)
    {
        sender->take(samples, frames);
    };

    std::string why;

    source.stream = devices().take(room ? SoundKind::Listen : SoundKind::Tap, room ? device : "", channels, take, &why);

    if (!source.stream)
    {
        close(line);
        return why.empty() ? "no-device" : why;
    }

    return {};
}

std::string HostSound::openVoice(const std::string& device)
{
    const auto player = std::make_shared<sound::SoundPlayer>(1);

    const auto played = [this](const std::int16_t* samples, std::size_t frames)
    {
        heardVoice(samples, frames);
    };

    player->onPlayed(played);

    const auto fill = [player](std::int16_t* samples, std::size_t frames)
    {
        player->fill(samples, frames);
    };

    std::string why;

    m_speaker = devices().play(device, 1, fill, &why);

    if (!m_speaker)
    {
        return why.empty() ? "no-device" : why;
    }

    const std::lock_guard lock(m_lock);

    m_voice = player;
    return {};
}

void HostSound::heardVoice(const std::int16_t* samples, std::size_t frames)
{
    const std::lock_guard lock(m_echoLock);

    for (Source& s : m_sources)
    {
        if (s.echo)
        {
            s.echo->played(samples, frames, 1);
        }
    }
}

void HostSound::play(const M::Sound& m)
{
    std::shared_ptr<sound::SoundPlayer> voice;

    {
        const std::lock_guard lock(m_lock);

        if (m.line == SoundLine::Voice && at(m.line).step == SoundStep::On)
        {
            voice = m_voice;
        }
    }

    if (voice)
    {
        voice->push(m.number, m.data);
    }
}

void HostSound::stop()
{
    bool asking = false;

    {
        const std::lock_guard lock(m_lock);

        if (std::exchange(m_over, true))
        {
            return;
        }

        asking = at(SoundLine::Room).step == SoundStep::Asking;

        for (Line& l : m_lines)
        {
            l.step = SoundStep::Off;
            l.time.set(false);
        }
    }

    if (asking)
    {
        m_host.asksMicrophone(false);
    }

    m_jobs.stop();

    for (const SoundLine line : { SoundLine::Voice, SoundLine::Machine, SoundLine::Room })
    {
        close(line);
    }
}

int HostSound::seconds(SoundLine line) const
{
    const std::lock_guard lock(m_lock);

    return m_lines[std::size_t(line)].time.seconds();
}

} // namespace updraft::desk
