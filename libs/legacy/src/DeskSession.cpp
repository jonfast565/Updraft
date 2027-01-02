#include "updraft/legacy/DeskSession.h"

#include "updraft/desk/Codecs.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

using desk::Codec;
using desk::InputEvent;
using desk::Wire;
using M = desk::Messages;

void DeskSession::received(const std::string& record, std::uint64_t now)
{
    if (over())
    {
        return;
    }

    const auto plain = m_channel.open(record);

    if (!plain)
    {
        return end("tampered");
    }

    const auto wire = Wire::decode(*plain);

    // nothing counts before Ready, and Ready only once
    if (!wire || m_live == std::holds_alternative<M::Ready>(*wire))
    {
        return end("protocol");
    }

    m_heard = now;

    if (!m_live)
    {
        m_joined = now;
    }

    const auto handleMessage = [this](const auto& x)
    {
        on(x);
    };

    std::visit(handleMessage, *wire);
}

void DeskSession::on(const M::Ready& m)
{
    if (std::find(m.codecs.begin(), m.codecs.end(), Codec::RunTiles) == m.codecs.end())
    {
        return end("unsupported");
    }

    m_fps = std::clamp(std::min(m.fps, m_opt.maxFps), 1, 60);
    m_live = true;
}

// None of it was offered.
void DeskSession::on(const M::SoundWish& m)
{
    if (!m.on)
    {
        return;
    }

    send(M::SoundState
    {
        m.line,
        desk::SoundStep::Off,
        "sound-unsupported"
    });
}

// Taken and given back as often as they like: whoever is there said yes to it at the start. Nothing stays pressed.
void DeskSession::on(const M::Control& m)
{
    const bool now = m.on && m_opt.control;

    if (!now)
    {
        m_controlled = controlled(m_heard);
        release();
    }
    else if (!m_controls)
    {
        m_since = m_heard;
    }

    m_controls = now;
    send(M::Controlled
    {
        now
    });

    if (now && !std::exchange(m_saidCannot, true))
    {
        cannotHold();
    }
}

// Input of somebody who only looks is refused here, whatever the viewer sends.
void DeskSession::on(const InputEvent& e)
{
    if (!m_controls)
    {
        return notice("view-only");
    }

    if (!m_screen.problem(true).empty())
    {
        return;
    }

    if (!m_screen.inject(e))
    {
        return notice("input-refused");
    }

    m_moved = m_heard;
    m_held.note(e);

    if (e.kind == InputEvent::Kind::Key && e.down)
    {
        ++m_keys;
    }

    if (e.kind == InputEvent::Kind::Button && e.down)
    {
        ++m_clicks;
    }

    if (e.kind != InputEvent::Kind::Text)
    {
        return;
    }

    const auto matches = [](char c)
    {
        return (c & 0xC0) != 0x80;
    };

    m_characters += std::count_if(e.text.begin(), e.text.end(), matches);
}

// One thread does everything here: a hook would keep all input waiting while the screen is read, and what the system
// has of its own hides Escape, which is the way out. So the person's mouse and keyboard go on working, and the viewer
// is told.
void DeskSession::cannotHold()
{
    send(M::Held
    {
        desk::LocalInput::Cannot
    });
}

void DeskSession::on(const M::Ack& m)
{
    const auto it = std::find(m_onTheWay.begin(), m_onTheWay.end(), m.frame);
    if (it != m_onTheWay.end())
    {
        m_onTheWay.erase(m_onTheWay.begin(), it + 1);
    }
}

void DeskSession::notice(const char* code)
{
    if (std::find(m_told.begin(), m_told.end(), code) != m_told.end())
    {
        return;
    }

    m_told.push_back(code);
    send(M::Notice
    {
        code
    });
}

void DeskSession::tick(std::uint64_t now)
{
    if (over())
    {
        return;
    }

    if (m_screen.ended())
    {
        return end("ended-here");
    }

    if (!m_live && now - m_began > m_opt.joinWithin)
    {
        return end("no-viewer");
    }

    if (m_live && now - m_joined > m_opt.longest)
    {
        return end("expired");
    }

    if (m_live && now - m_heard > m_opt.quietEnd)
    {
        return end("timeout");
    }

    if (m_live && now - m_heard > m_opt.quietRelease)
    {
        release();
    }

    if (now - m_checked < 400)
    {
        return;
    }

    m_checked = now;
    look();
}

// What can be shown now is looked at all the time, as the agent does it.
bool DeskSession::look()
{
    const std::string why = m_screen.problem(false);

    if (!why.empty())
    {
        end(why == "view-unsupported" ? "capture" : "locked");
    }

    return why.empty();
}

std::uint64_t DeskSession::left(std::uint64_t now) const
{
    const std::uint64_t gone = m_live ? now - m_joined : 0;

    return gone < m_opt.longest ? m_opt.longest - gone : 0;
}

void DeskSession::welcome(std::uint64_t now)
{
    M::Welcome welcome;
    welcome.scope = m_opt.control ? desk::Scope::Control : desk::Scope::View;
    welcome.whyNot = m_opt.control ? std::string() : m_opt.whyNotControl;
    welcome.seconds = std::uint32_t(left(now) / 1000);
    welcome.backend = m_screen.backend();

    welcome.displays =
    {
        {
            "Screen",
            m_tiles.shape().width,
            m_tiles.shape().height,
            true
        }
    };

    send(welcome);

    M::SoundOffer none;

    none.whyNot.fill("sound-unsupported");
    send(none);
}

void DeskSession::draw(std::uint64_t now, int reading, std::size_t most)
{
    if (!m_live || over() || now < m_due || m_onTheWay.size() >= kFrames)
    {
        return;
    }

    if (!look())
    {
        return;
    }

    const bool other = m_tiles.look();

    if (!desk::Codecs::validSize(m_tiles.shape().width, m_tiles.shape().height))
    {
        return end("capture");
    }

    if (std::exchange(m_welcome, false) || other)
    {
        welcome(now);
        m_key = true;
    }

    m_due = now + std::uint64_t(1000 / m_fps);

    if (std::exchange(m_key, false))
    {
        picture(m_tiles.key(), true, now);
    }

    std::string data;

    if (!m_tiles.changes(std::min(most, kPacket), reading, &data))
    {
        return end("capture");
    }

    if (data.empty())
    {
        // Nothing new: where looking takes long, the computer gets as much time for itself.
        const std::uint64_t ready = m_screen.milliseconds();

        m_due = std::max(m_due, ready + (ready - std::min(ready, now)));
        return;
    }

    m_moved = now;
    picture(std::move(data), false, now);
}

int DeskSession::pause(std::uint64_t now) const
{
    if (!m_live || now - m_moved > kBusy)
    {
        return kQuietPause;
    }

    return m_due > now ? int(m_due - now) : 0;
}

void DeskSession::picture(std::string data, bool key, std::uint64_t now)
{
    M::Video video;
    video.frame = ++m_frame;
    video.codec = Codec::RunTiles;
    video.key = key;
    video.width = m_tiles.shape().width;
    video.height = m_tiles.shape().height;
    video.captured = now * 1000;
    video.total = std::uint32_t(data.size());

    for (std::size_t at = 0; at < data.size(); at += M::kChunk)
    {
        // a key picture of the largest screen has more than one
        video.offset = std::uint32_t(at);
        video.data = std::string_view(data).substr(at, M::kChunk);
        send(video);
    }

    m_onTheWay.push_back(video.frame);
}

void DeskSession::release()
{
    for (const InputEvent& e : m_held.takeReleases())
    {
        m_screen.inject(e);
    }
}

void DeskSession::end(const std::string& reason)
{
    if (over())
    {
        return;
    }

    m_reason = reason;
    release();
}

void DeskSession::finish(std::uint64_t now)
{
    end("ended-here");
    m_ended = now;

    if (m_live)
    {
        send(M::Bye
        {
            m_reason
        });
    }
}

fleet::DeskEnding::Counts DeskSession::counts(std::uint64_t now) const
{
    const std::uint64_t until = m_ended ? m_ended : now;
    return
    {
        m_live ? std::int64_t((until - m_joined) / 1000) : 0, m_characters, m_keys, m_clicks,
        std::int64_t((controlled(until) + 500) / 1000)
    };
}

std::uint64_t DeskSession::controlled(std::uint64_t now) const
{
    return m_controlled + (m_controls ? now - m_since : 0);
}

} // namespace updraft::legacy
