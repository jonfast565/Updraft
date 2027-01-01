#include "updraft/desk/HostSession.h"

#include "ControlTurn.h"
#include "PictureSender.h"
#include "PointerFeed.h"
#include "ScreenWatch.h"
#include "SessionMacro.h"
#include "sound/HostSound.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/PointerPack.h"
#include "updraft/fleet/SessionProof.h"

#include <algorithm>
#include <utility>

namespace updraft::desk
{

using std::chrono::milliseconds;
using M = Messages;

namespace
{

constexpr std::size_t kMaxQueued =
    M::kMaxVideo + 8 * 1024 * 1024; // one packet of the largest size, and what comes with it

}

// The session as its pictures and its input know it.
class HostSession::Showing final : public PictureHost, public TurnHost, public SoundHost
{
public:
    explicit Showing(HostSession& session)
        : m_session(session)
    {}

    bool live() const override { return m_session.m_state == State::Live; }

    bool linkFull() const override { return m_session.linkFull(); }

    std::size_t piece() const override { return m_session.piece(); }

    bool waitForRoom() override { return m_session.waitForRoom(); }

    // What a moment of everything takes, at most: behind more than that it would come too late.
    bool soundFits() const override { return m_session.m_link->queued() <= 5 * M::kSoundChunk; }

    void asksMicrophone(bool asking) override
    {
        if (m_session.m_events.microphone)
        {
            m_session.m_events.microphone(asking);
        }
    }

    void sounds(SoundLine line, bool on) override
    {
        if (m_session.m_events.sounds)
        {
            m_session.m_events.sounds(line, on);
        }
    }

    bool usable() override { return m_session.usable(); }

    bool macroRuns() const override { return m_session.m_macro->running(); }

    bool macroWaits() const override { return m_session.m_macro->paused(); }

    void stopMacro() override { m_session.m_macro->stop("ended-by-viewer"); }

    void send(const Wire::Any& m) override { m_session.send(m); }

    void answer(const Wire::Any& m) override { m_session.answer(m); }

    void end(const std::string& reason) override { m_session.end(reason); }

    void steers(double x, double y) override
    {
        const std::lock_guard lock(m_session.m_lock);

        m_session.m_pointer->steered(x, y);
    }

    void held(LocalInput state) override
    {
        if (m_session.m_events.held)
        {
            m_session.m_events.held(state);
        }
    }

    void controlled(bool on) override
    {
        if (m_session.m_events.controlled)
        {
            m_session.m_events.controlled(on);
        }
    }

private:
    HostSession& m_session;
};

HostSession::HostSession(Desktop& desktop, Options options, Events events)
    : m_desktop(desktop),
      m_opt(std::move(options)),
      m_events(std::move(events)),
      m_keys(Handshake::KeyPair::make()),
      m_transcript(fleet::SessionProof::text(m_opt.session, m_opt.viewerKey, m_keys.publicKey, m_opt.machineId))
{
    m_anyCodec = m_opt.codecs.empty();

    if (m_anyCodec)
    {
        m_opt.codecs = Codecs::encoders();
    }

    m_secure = Handshake::host(m_keys, m_opt.viewerKey, m_transcript);

    if (m_secure)
    {
        m_code = m_secure->code;
    }

    m_showing = std::make_unique<Showing>(*this);
    m_pictures = std::make_unique<PictureSender>(*m_showing, m_lock);
    m_pointer = std::make_unique<PointerFeed>();
    m_turn = std::make_unique<ControlTurn>(
        m_desktop, *m_showing,
        ControlTurn::Options
        {
            m_opt.scope == Scope::Control,
            m_opt.whyNotControl,
            m_opt.hold,
            m_opt.attention
        });
    m_screen = std::make_unique<ScreenWatch>(m_desktop, m_opt.unattended);
    makeMacro();
    makeSound();
}

// A microphone needs somebody there who says yes.
void HostSession::makeSound()
{
    const bool nobody = m_opt.unattended || !m_events.microphone;

    m_sound = std::make_unique<HostSound>(
        *m_showing,
        HostSound::Options
        {
            m_opt.whyNotSound,
            m_opt.whyNotMicrophone.empty() && nobody ? "unattended" : m_opt.whyNotMicrophone,
            m_opt.sound
        });
}

std::size_t HostSession::piece() const
{
    return m_sound->any() ? M::kSoundChunk : M::kChunk;
}

// Without sound a picture goes out whole. With it, its pieces wait for each other, so that sound gets in between.
bool HostSession::waitForRoom()
{
    const auto since = Clock::now();
    while (m_sound->any() && linkFull())
    {
        {
            std::unique_lock lock(m_lock);

            const auto over = [this]
            {
                return !m_reason.empty();
            };

            if (m_wake.wait_for(lock, milliseconds(3), over))
            {
                return false;
            }
        }

        if (!tick(Clock::now()))
        {
            return false;
        }

        if (Clock::now() - since > m_opt.quietEnd)
        {
            end("timeout");
            return false;
        }
    }

    return true;
}

void HostSession::makeMacro()
{
    const auto over = [this]
    {
        return !m_reason.empty();
    };

    const auto count = [this](const MacroPlayer::Progress& p)
    {
        const std::lock_guard lock(m_lock);

        m_summary.characters += p.characters;
        m_summary.keys += p.keys;
        m_summary.clicks += p.clicks;
    };

    const auto tell = [this](const MacroPlayer::Progress& p)
    {
        tellMacro(p);
    };

    m_macro = std::make_unique<SessionMacro>(m_desktop, SessionMacro::Host
    {
        m_lock,
        over,
        count,
        tell
    });
}

void HostSession::tellMacro(const MacroPlayer::Progress& p)
{
    send(M::MacroState
    {
        p.running,
        p.paused,
        std::uint32_t(p.steps),
        std::uint32_t(p.of),
        p.reason
    });

    if (m_events.macro)
    {
        m_events.macro(p);
    }
}

HostSession::~HostSession()
{
    m_silent = true;
    end("ended-here");

    m_thread.wait();
}

void HostSession::start(Identity identity, std::unique_ptr<Link> link)
{
    m_link = std::move(link);
    m_identity = std::move(identity);

    {
        const std::lock_guard lock(m_lock);

        m_state = State::Opening;
        m_began = Clock::now();
    }

    const auto work = [this]
    {
        run();
    };

    m_thread.start(work);
}

// The first reason stands.
void HostSession::end(const std::string& reason)
{
    {
        const std::lock_guard lock(m_lock);

        if (!m_reason.empty())
        {
            return;
        }

        m_reason = reason;
    }

    m_macro->signal(reason); // at once, not when the session's thread comes round to it
    m_wake.notify_all();
    m_desktop.interrupt();
}

void HostSession::run()
{
    if (prepare())
    {
        loop();
    }

    finish();
}

bool HostSession::prepare()
{
    std::string why;

    if (!m_secure)
    {
        end("protocol");
        return false;
    }

    if (!m_desktop.open(m_opt.scope, &why))
    {
        end(m_desktop.refusal());
        return false;
    }

    if (const std::string refusal = m_desktop.controlRefusal(); m_turn->allowed() && !refusal.empty())
    {
        m_turn->refuse(refusal);
    }

    const auto onEnded = [this](const std::string& reason)
    {
        end(reason);
    };

    m_desktop.onEnded(onEnded);

    {
        const std::lock_guard lock(m_lock);

        if (!m_reason.empty())
        {
            return false;
        }

        m_state = State::Waiting;
        m_began = Clock::now();
        m_screen->begin(m_began);
    }

    Link::Events events;

    events.opened = [this]
    {
        opened();
    };

    events.received = [this](const std::string& m)
    {
        received(m);
    };

    events.closed = [this](const std::string&)
    {
        end("disconnected");
    };

    m_link->open(std::move(events));
    return true;
}

void HostSession::loop()
{
    for (;;)
    {
        std::optional<int> select;

        {
            std::unique_lock lock(m_lock);
            const auto now = Clock::now();
            auto until = now + milliseconds(100);

            until = std::min<Clock::time_point>(until, m_pictures->wakeAt(now));
            until = std::min(until, pointerDue());

            const auto hasWork = [this]
            {
                return !m_reason.empty() || m_select || m_pictures->due(Clock::now()) || pointerDue() <= Clock::now();
            };

            m_wake.wait_until(lock, until, hasWork);

            if (!m_reason.empty())
            {
                return;
            }

            select = std::exchange(m_select, std::nullopt);
        }

        if (select && !capture(*select))
        {
            return;
        }

        const auto now = Clock::now();

        if (!tick(now))
        {
            return;
        }

        sendPointer(now);
        m_pictures->send(now);
    }
}

bool HostSession::tick(Clock::time_point now)
{
    std::unique_lock lock(m_lock);

    m_pictures->check(now);

    if (!m_turn->changed() && now - m_checked < milliseconds(400))
    {
        return true;
    }

    m_checked = now;

    const bool live = m_state == State::Live;
    const auto quiet = now - m_heard;
    const bool letGo = live && quiet > m_opt.quietRelease && !m_released;

    if (letGo)
    {
        m_released = true;
    }

    const bool expired = live && now - m_joined > m_opt.longest;
    const bool late = !live && now - m_began > m_opt.joinWithin;

    lock.unlock();

    // The limits come first: a system prompt that is left open does not make a session longer.
    if (expired)
    {
        end("expired");
    }
    else if (late)
    {
        end("no-viewer");
    }
    else if (live && quiet > m_opt.quietEnd)
    {
        end("timeout");
    }
    else if (const std::string over = m_screen->look(letGo, now); !over.empty())
    {
        end(over);
    }
    else
    {
        bool there = false;

        {
            const std::lock_guard quick(m_lock);

            there = !m_released;
        }

        m_turn->hold(there);
        return true;
    }

    lock.lock();
    return m_reason.empty();
}

void HostSession::finish()
{
    m_desktop.holdLocal(false); // first of all
    m_macro->stop("ended");
    m_desktop.stopCapture();

    if (m_pointer->apart())
    {
        m_desktop.pointerApart({});
    }

    m_desktop.releaseAll();
    m_sound->stop();
    m_desktop.onEnded({});

    Summary summary;
    bool live = false;

    {
        const std::lock_guard lock(m_lock);

        live = m_state == State::Live;
        m_state = State::Ending;
        m_summary.reason = m_reason;

        if (live)
        {
            m_summary.seconds = int(std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - m_joined).count());
        }

        m_summary.frames = m_pictures->sent();
        m_summary.controlled = m_turn->seconds();
        m_summary.characters += m_turn->count().characters;
        m_summary.keys += m_turn->count().keys;
        m_summary.clicks += m_turn->count().clicks;

        for (int i = 0; i < kSoundLines; ++i)
        {
            m_summary.sound[std::size_t(i)] = m_sound->seconds(SoundLine(i));
        }

        summary = m_summary;
        m_pictures->drop();
    }

    if (live)
    {
        send(M::Bye
        {
            summary.reason
        });
    }

    m_link->close();
    m_macro->stop("ended"); // and one more time, for what was on its way while the link closed
    m_desktop.releaseAll();
    m_desktop.close();

    if (m_events.ended && !m_silent)
    {
        m_events.ended(summary);
    }
}

void HostSession::opened()
{
    m_link->send(Handshake::encode({ m_keys.publicKey, m_identity.machineKey, m_identity.signature }));
}

void HostSession::received(const std::string& message)
{
    std::optional<std::string> plain;

    {
        const std::lock_guard lock(m_sendLock);

        plain = m_secure->channel.open(message);
    }

    if (!plain)
    {
        return end("tampered");
    }

    const auto wire = Wire::decode(*plain);

    if (!wire)
    {
        return end("protocol");
    }

    {
        const std::lock_guard lock(m_lock);

        if (!m_reason.empty())
        {
            return;
        }

        m_heard = Clock::now();
        m_released = false;

        // nothing counts before Ready, and Ready only once
        if ((m_state == State::Live) == std::holds_alternative<M::Ready>(*wire))
        {
            m_reason = "protocol";
            m_wake.notify_all();
            return;
        }
    }

    const auto handleMessage = [this](const auto& x)
    {
        on(x);
    };

    std::visit(handleMessage, *wire);
}

void HostSession::on(const M::Ready& m)
{
    const auto codecs = m_anyCodec && m.lighter ? Codecs::encoders(true) : m_opt.codecs;

    const auto matches = [&](Codec c)
    {
        return std::find(m.codecs.begin(), m.codecs.end(), c) != m.codecs.end();
    };

    const auto common = std::find_if(codecs.begin(), codecs.end(), matches);

    if (common == codecs.end())
    {
        return end("unsupported");
    }

    {
        const std::lock_guard lock(m_lock);

        m_lighter = m.lighter;

        const bool keeps = m_lighter && std::find(m.codecs.begin(), m.codecs.end(), Codec::KeptTiles) != m.codecs.end();

        const Codec tiles = keeps ? Codec::KeptTiles : Codec::Tiles;

        m_pictures->agree(*common == Codec::Tiles ? tiles : *common, tiles, std::min(m.fps, m_opt.maxFps));
        m_state = State::Live;
        m_joined = Clock::now();

        const auto displays = m_desktop.displays();

        const auto isPrimary = [](const Display& d)
        {
            return d.primary;
        };

        const auto primary = std::find_if(displays.begin(), displays.end(), isPrimary);

        m_select = primary == displays.end() ? 0 : int(primary - displays.begin());
    }

    m_wake.notify_all();

    if (m_events.live)
    {
        m_events.live();
    }

    m_sound->begin();
}

void HostSession::on(const InputEvent& e)
{
    m_turn->input(e);
}

void HostSession::on(const M::Control& m)
{
    m_turn->take(m.on);
    m_wake.notify_all();
}

void HostSession::on(const M::SoundWish& m)
{
    m_sound->wish(m);
}

void HostSession::on(const M::Sound& m)
{
    if (m.line != SoundLine::Voice)
    {
        return end("protocol"); // the others are the machine's
    }

    m_sound->play(m);
}

void HostSession::answerMicrophone(bool yes)
{
    m_sound->answerMicrophone(yes);
}

void HostSession::endMicrophone()
{
    m_sound->endMicrophone();
}

void HostSession::on(const M::Hold& m)
{
    m_turn->wishHold(m.on);
}

void HostSession::on(const M::Ack& m)
{
    {
        const std::lock_guard lock(m_lock);

        m_pictures->acknowledged(m.frame, Clock::now());
    }

    m_wake.notify_all();
}

// Each place is gone to, so that what is drawn by hand there is as round as here.
void HostSession::on(const M::Moves& m)
{
    if (!m_lighter)
    {
        return end("protocol");
    }

    if (m.ack)
    {
        on(M::Ack
        {
            m.ack
        });
    }

    for (const auto& step : m.steps)
    {
        const auto follow = m_trail.follow(m.display, step);

        if (!follow)
        {
            return end("protocol");
        }

        on(*follow);
    }
}

void HostSession::on(const M::Pace& m)
{
    if (!m_lighter)
    {
        return end("protocol");
    }

    {
        const std::lock_guard lock(m_lock);

        m_pictures->limit(std::min(m.fps, m_opt.maxFps));
    }

    m_wake.notify_all();
}

void HostSession::on(const M::NeedKey&)
{
    const std::lock_guard lock(m_lock);

    m_pictures->needKey();
}

void HostSession::on(const M::Select& m)
{
    if (std::size_t(m.display) >= m_desktop.displays().size())
    {
        return;
    }

    {
        const std::lock_guard lock(m_lock);

        m_select = m.display;
    }

    m_wake.notify_all();
}

void HostSession::on(const M::Ping& m)
{
    answer(M::Pong
    {
        m.stamp
    });
}

void HostSession::on(const M::StopMacro&)
{
    m_macro->stop("ended-by-viewer");
}

void HostSession::on(const M::Bye&)
{
    end("ended-by-viewer");
}

void HostSession::on(const M::PlayMacro& m)
{
    if (!m_turn->allowed() || !m_opt.macros)
    {
        return answer(M::Notice
        {
            "macros-off"
        });
    }

    if (m_macro->running())
    {
        return answer(M::Notice
        {
            "macro-busy"
        });
    }

    if (!m_turn->taken())
    {
        return answer(M::Notice
        {
            "view-only"
        });
    }

    std::string why;
    auto macro = fleet::Macro::parse(m.json, &why);

    if (!macro || std::size_t(macro->display) >= m_desktop.displays().size())
    {
        return answer(M::Notice
        {
            "macro-invalid"
        });
    }

    m_macro->play(std::move(*macro));
}

void HostSession::resumeMacro()
{
    m_macro->resume();
}

bool HostSession::usable()
{
    return m_opt.unattended || m_desktop.sessionState() == SessionState::Active;
}

void HostSession::send(const Wire::Any& m)
{
    const std::string plain = Wire::encode(m);
    {
        const std::lock_guard lock(m_sendLock);

        if (m_link->queued() <= kMaxQueued)
        {
            return m_link->send(m_secure->channel.seal(plain));
        }
    }

    end("timeout"); // it has not taken anything for a long time
}

// Small answers cost the viewer nothing to ask for: one that asks without reading them gets none.
void HostSession::answer(const Wire::Any& m)
{
    if (!linkFull())
    {
        send(m);
    }
}

void HostSession::pointed(Pointer p)
{
    {
        const std::lock_guard lock(m_lock);

        m_pointer->pointed(std::move(p));
    }

    m_wake.notify_all();
}

Clock::time_point HostSession::pointerDue() const
{
    return m_state == State::Live ? m_pointer->due() : Clock::time_point::max();
}

void HostSession::sendPointer(Clock::time_point now)
{
    {
        const std::lock_guard lock(m_lock);

        if (pointerDue() > now)
        {
            return;
        }
    }

    const bool shown = usable(); // while pictures are held back, so is this
    PointerFeed::News news;

    {
        const std::lock_guard lock(m_lock);

        news = m_pointer->take(now, shown && !linkFull());
    }

    if (const auto pack = news.look ? PointerPack::pack(*news.look) : std::nullopt)
    {
        send(*pack);
    }

    if (news.at)
    {
        send(*news.at);
    }
}

void HostSession::offer(Frame f)
{
    {
        const std::lock_guard lock(m_lock);

        m_pictures->offer(std::move(f));
    }

    m_wake.notify_all();
}

bool HostSession::capture(int display)
{
    m_desktop.stopCapture();

    int fps = 60;

    {
        const std::lock_guard lock(m_lock);

        m_display = display;
        m_pictures->begin();
        fps = m_opt.maxFps;

        if (!m_lighter)
        {
            fps = m_pictures->fps(); // else it may ask for more again later
        }

        m_pointer->begin();
    }

    const auto sink = [this](Pointer p)
    {
        pointed(std::move(p));
    };

    const bool apart = m_lighter && m_desktop.pointerApart(sink);
    {
        const std::lock_guard lock(m_lock);

        m_pointer->setApart(apart);
    }

    const bool encodes = m_pictures->makeEncoder();

    welcome();

    const auto sizes = [this]
    {
        std::vector<std::pair<int, int>> v;

        for (const Display& d : m_desktop.displays())
        {
            v.emplace_back(d.width, d.height);
        }

        return v;
    };

    const auto before = sizes();
    std::string why;

    const auto offerFrame = [this](Frame f)
    {
        offer(std::move(f));
    };

    if (encodes && m_desktop.startCapture(display, fps, offerFrame, &why))
    {
        if (sizes() != before)
        {
            welcome(); // a scaled Wayland screen's pixels are known only once it is captured
        }

        return true;
    }

    end("capture");
    return false;
}

void HostSession::welcome()
{
    M::Welcome welcome;
    welcome.scope = m_turn->allowed() ? Scope::Control : Scope::View;
    welcome.whyNot = m_turn->allowed() ? std::string() : m_turn->whyNot();
    welcome.macros = m_opt.macros && m_turn->allowed();
    welcome.backend = m_desktop.backend();
    welcome.displays = m_desktop.displays();

    if (welcome.displays.size() > 16)
    {
        welcome.displays.resize(16);
    }

    {
        const std::lock_guard lock(m_lock);
        const auto left = m_opt.longest - (Clock::now() - m_joined);

        welcome.seconds =
            std::uint32_t(std::max<std::int64_t>(0, std::chrono::duration_cast<std::chrono::seconds>(left).count()));
        welcome.display = m_display;
        welcome.lighter = m_lighter;
        welcome.pointerApart = m_pointer->apart();
    }

    send(welcome);
}

} // namespace updraft::desk
