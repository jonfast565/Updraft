#include "updraft/desk/ViewerSession.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/PointerPack.h"
#include "updraft/fleet/SessionProof.h"

#include <algorithm>

namespace updraft::desk
{

using std::chrono::milliseconds;
using M = Messages;

namespace
{

// each by itself; in one message
constexpr auto kMoveEvery = milliseconds(8);
constexpr auto kMovesEvery = milliseconds(16);

std::uint64_t micros(Clock::time_point t)
{
    return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(t.time_since_epoch()).count());
}

}

ViewerSession::ViewerSession(std::unique_ptr<Link> link, Options options, Events events)
    : m_link(std::move(link)),
      m_opt(std::move(options)),
      m_events(std::move(events))
{
    if (m_opt.codecs.empty())
    {
        m_opt.codecs = Codecs::decoders();
    }

    makeSound();
}

void ViewerSession::makeSound()
{
    ViewerSound::Options options;
    options.devices = m_opt.sound;

    options.send = [this](const Wire::Any& m)
    {
        if (m_trusted)
        {
            post(m);
        }
    };

    options.soundFits = [this]
    {
        return m_trusted && m_link->queued() <= 5 * M::kSoundChunk;
    };

    options.changed = [this]
    {
        if (m_events.sound && !m_silent)
        {
            m_events.sound();
        }
    };

    m_sound = std::make_unique<ViewerSound>(std::move(options));
}

ViewerSession::~ViewerSession()
{
    m_silent = true;
    end();

    m_thread.wait();
}

void ViewerSession::start()
{
    const auto work = [this]
    {
        run();
    };

    m_thread.start(work);
}

void ViewerSession::end()
{
    stop("ended-by-viewer");
}

void ViewerSession::stop(const std::string& reason)
{
    {
        const std::lock_guard lock(m_lock);

        if (m_reason.empty())
        {
            m_reason = reason;
        }
    }

    m_wake.notify_all();
}

void ViewerSession::run()
{
    Link::Events events;

    events.received = [this](const std::string& m)
    {
        received(m);
    };

    events.closed = [this](const std::string& reason)
    {
        stop(reason.empty() ? "disconnected" : reason);
    };

    m_link->open(std::move(events));

    std::string reason;

    for (;;)
    {
        {
            std::unique_lock lock(m_lock);

            const auto hasWork = [this]
            {
                return !m_reason.empty() || !m_queue.empty();
            };

            m_wake.wait_for(lock, milliseconds(8), hasWork);
            reason = m_reason;
        }

        if (!reason.empty())
        {
            break;
        }

        work(Clock::now());
    }

    if (reason == "ended-by-viewer")
    {
        post(M::Bye
        {
            reason
        });
    }

    m_sound->stop();
    m_link->close();

    if (m_events.ended && !m_silent)
    {
        m_events.ended(reason);
    }
}

void ViewerSession::work(Clock::time_point now)
{
    {
        const std::lock_guard lock(m_sendLock);

        if (now - m_moveSent >= moveEvery())
        {
            sendMove(now);
        }
    }

    std::optional<Pending> next;
    bool ping = false;
    bool quiet = false;

    {
        const std::lock_guard lock(m_lock);

        if (!m_queue.empty())
        {
            next = std::move(m_queue.front());
            m_queue.pop_front();
            m_queuedBytes -= next->packet.data.size();
        }

        const bool joined = m_heard != Clock::time_point{};

        ping = joined && now - m_pinged > milliseconds(1000);
        quiet = joined && now - m_heard > m_opt.quietEnd;

        if (ping)
        {
            m_pinged = now;
        }

        const double secs = std::chrono::duration<double>(now - m_counted).count();
        if (secs >= 1)
        {
            m_stats.fps = m_frames / secs;
            m_stats.megabits = double(m_bytes) * 8 / 1e6 / secs;
            m_frames = 0;
            m_bytes = 0;
            m_counted = now;
        }
    }

    if (ping)
    {
        post(M::Ping
        {
            micros(now)
        });
    }

    if (quiet)
    {
        return stop("timeout");
    }

    if (next)
    {
        decode(next->frame, next->packet, next->captured);
    }
}

void ViewerSession::received(const std::string& message)
{
    std::optional<std::string> plain;

    {
        std::unique_lock lock(m_sendLock);
        if (!m_secure)
        {
            lock.unlock();
            return hello(message);
        }

        plain = m_secure->channel.open(message);
    }

    if (!plain)
    {
        return stop("tampered");
    }

    const auto wire = Wire::decode(*plain);

    if (!wire)
    {
        return stop("protocol");
    }

    {
        const std::lock_guard lock(m_lock);

        if (!m_reason.empty())
        {
            return;
        }

        m_heard = Clock::now();
        m_bytes += message.size();
    }

    const auto handleMessage = [this](const auto& x)
    {
        on(x);
    };

    std::visit(handleMessage, *wire);
}

// The machine must have signed this very handshake, with its own key, before anything is sent to it.
void ViewerSession::hello(const std::string& message)
{
    const auto handshake = Handshake::decode(message);

    if (!handshake)
    {
        return stop("protocol");
    }

    const std::string transcript =
        fleet::SessionProof::text(m_opt.session, m_opt.keys.publicKey, handshake->hostKey, m_opt.machineId);

    if (!fleet::SessionProof::approvedBy(handshake->machineKey, handshake->signature, transcript))
    {
        return stop("not-the-machine");
    }

    if (!m_opt.expectedKey.empty() && m_opt.expectedKey != handshake->machineKey)
    {
        return stop("key-changed");
    }

    auto keys = Handshake::viewer(m_opt.keys, handshake->hostKey, transcript);

    if (!keys)
    {
        return stop("protocol");
    }

    const std::string code = keys->code;

    {
        const std::lock_guard lock(m_sendLock);

        m_secure = std::move(keys);
    }

    {
        const std::lock_guard lock(m_lock);

        m_heard = m_pinged = m_counted = Clock::now();
    }

    m_trusted = !m_opt.expectedKey.empty();

    if (m_events.answered)
    {
        m_events.answered(handshake->machineKey, code, m_trusted);
    }

    std::vector<Codec> codecs = m_opt.codecs;

    if (m_opt.lighter && std::find(codecs.begin(), codecs.end(), Codec::Tiles) != codecs.end())
    {
        codecs.push_back(Codec::KeptTiles);
    }

    post(M::Ready
    {
        codecs,
        m_opt.fps,
        m_opt.lighter
    });
}

void ViewerSession::on(const M::Welcome& m)
{
    if (m.lighter && !m_opt.lighter)
    {
        return stop("protocol");
    }

    {
        const std::lock_guard lock(m_sendLock);

        const bool first = m.lighter && !std::exchange(m_light, m.lighter);
        if (first && !m_watched)
        {
            seal(M::Pace
            {
                1
            });
        }
    }

    if (m_events.welcome)
    {
        m_events.welcome(m);
    }
}

void ViewerSession::on(const M::PointerLook& m)
{
    const auto look = PointerPack::open(m);

    if (!look)
    {
        return stop("protocol");
    }

    if (m_events.pointerLook)
    {
        m_events.pointerLook(look);
    }
}

// Chunks of one packet follow each other; anything else in between means the packet is lost.
void ViewerSession::on(const M::Video& m)
{
    if (m.offset == 0)
    {
        m_partial = Pending
        {
            m.frame,
            Packet
            {
                m.codec,
                m.key,
                m.width,
                m.height,
                {}
            },
            m.captured
        };
    }

    if (!m_partial || m_partial->frame != m.frame || m_partial->packet.data.size() != m.offset)
    {
        return stop("protocol");
    }

    m_partial->packet.data.append(m.data);

    if (m_partial->packet.data.size() < m.total)
    {
        return;
    }

    const std::size_t size = m_partial->packet.data.size();
    {
        const std::lock_guard lock(m_lock);

        const bool room = m_queue.size() < kMaxWaiting && m_queuedBytes + size <= kMaxWaitingBytes;
        if (room)
        {
            m_queue.push_back(std::move(*m_partial));
            m_queuedBytes += size;
        }
        else if (m_reason.empty())
        {
            m_reason = "protocol";
        }
    }

    m_partial.reset();
    m_wake.notify_all();
}

void ViewerSession::on(const M::Pong& m)
{
    const std::uint64_t now = micros(Clock::now());
    const std::lock_guard lock(m_lock);

    if (m.stamp <= now)
    {
        m_stats.roundTripMs = double(now - m.stamp) / 1000;
    }
}

void ViewerSession::decode(std::uint32_t frame, const Packet& p, std::uint64_t captured)
{
    if (!m_decoder || p.codec != m_codec)
    {
        m_codec = p.codec;
        m_decoder = Codecs::decoder(p.codec);
        m_waitingForKey = !p.key;

        if (!m_decoder)
        {
            return stop("unsupported");
        }
    }

    std::string why;
    ImagePtr image;

    if (!m_waitingForKey || p.key)
    {
        image = m_decoder->decode(p, &why);
    }

    if (!image)
    {
        if (!m_waitingForKey || p.key)
        {
            post(M::NeedKey{}); // once per loss
        }

        m_waitingForKey = true;
    }
    else
    {
        m_waitingForKey = false;
    }

    acknowledge(frame);

    if (!image)
    {
        return;
    }

    {
        const std::lock_guard lock(m_lock);

        ++m_frames;
    }

    if (m_events.picture && !m_silent)
    {
        m_events.picture({ image, frame, p.codec, captured });
    }
}

// A press must land where the pointer is, so it takes the waiting move with it, in one go.
void ViewerSession::send(const InputEvent& e)
{
    if (!m_trusted)
    {
        return;
    }

    const std::lock_guard lock(m_sendLock);
    const auto now = Clock::now();

    if (e.kind == InputEvent::Kind::Move)
    {
        if (m_light)
        {
            addStep(e, now);
        }

        m_move = e;
    }

    const bool due = e.kind != InputEvent::Kind::Move || now - m_moveSent >= moveEvery();
    if (due)
    {
        sendMove(now);
    }

    if (e.kind != InputEvent::Kind::Move)
    {
        seal(e);
    }
}

void ViewerSession::addStep(const InputEvent& move, Clock::time_point now)
{
    if (m_move && m_move->display != move.display)
    {
        sendMove(now);
    }

    if (m_steps.size() == M::kMaxSteps)
    {
        sendMove(now);
    }

    m_steps.push_back(m_trail.stepTo(move.x, move.y));
}

std::chrono::milliseconds ViewerSession::moveEvery() const
{
    return m_light ? kMovesEvery : kMoveEvery;
}

// Along with a movement, when one is waiting to go out anyway.
void ViewerSession::acknowledge(std::uint32_t frame)
{
    const std::lock_guard lock(m_sendLock);

    if (m_light && m_move)
    {
        sendMove(Clock::now(), frame);
    }
    else
    {
        seal(M::Ack
        {
            frame
        });
    }
}

void ViewerSession::setWatched(bool on)
{
    const std::lock_guard lock(m_sendLock);

    if (std::exchange(m_watched, on) != on && m_light)
    {
        seal(M::Pace
        {
            on ? m_opt.fps : 1
        });
    }
}

void ViewerSession::sendMove(Clock::time_point now, std::uint32_t ack)
{
    if (!m_move)
    {
        return;
    }

    if (m_steps.empty())
    {
        // it was waiting from before the machine said that it takes them together
        seal(*m_move);

        if (ack)
        {
            seal(M::Ack
            {
                ack
            });
        }
    }
    else
    {
        seal(M::Moves
        {
            m_move->display,
            ack,
            std::exchange(m_steps, {})
        });
    }

    m_move.reset();
    m_moveSent = now;
}

void ViewerSession::post(const Wire::Any& m)
{
    const std::lock_guard lock(m_sendLock);

    seal(m);
}

void ViewerSession::seal(const Wire::Any& m)
{
    if (m_secure)
    {
        m_link->send(m_secure->channel.seal(Wire::encode(m)));
    }
}

ViewerSession::Stats ViewerSession::stats() const
{
    const std::lock_guard lock(m_lock);

    return m_stats;
}

} // namespace updraft::desk
