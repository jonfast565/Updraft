#include "updraft/desk/HostSession.h"

#include "updraft/desk/Picture.h"
#include "updraft/desk/PointerPack.h"
#include "updraft/fleet/SessionProof.h"

#include <algorithm>
#include <cmath>

namespace updraft::desk
{

using std::chrono::milliseconds;
using M = Messages;

namespace
{

constexpr auto kPointerEvery = milliseconds(16);
constexpr auto kSteering =
    milliseconds(400);                // after the viewer's last movement the pointer may still be on its way there
constexpr double kSamePlace = 0.0015; // of the display: about two pixels
constexpr std::size_t kMaxQueued =
    M::kMaxVideo + 8 * 1024 * 1024; // one packet of the largest size, and what comes with it

}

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
}

HostSession::~HostSession()
{
    m_silent = true;
    end("ended-here");

    if (m_thread.joinable())
    {
        m_thread.join();
    }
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

    m_thread = std::thread(work);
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

    signalMacro(reason); // at once, not when the session's thread comes round to it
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
        m_began = m_knownAt = Clock::now();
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

            if (m_slot && m_pacer && m_pacer->nextAt() > now)
            {
                until = std::min(m_pacer->nextAt(), until);
            }

            if (m_slot && linkFull())
            {
                until = std::min(until, now + milliseconds(5)); // nothing tells us when it drains
            }

            until = std::min(until, pointerDue());
            const auto hasWork = [this]
            {
                return !m_reason.empty() || m_select || pictureDue(Clock::now()) || pointerDue() <= Clock::now();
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
        sendPicture(now);
    }
}

bool HostSession::pictureDue(Clock::time_point now) const
{
    return m_state == State::Live && m_slot && m_pacer && m_pacer->maySend(now) && !linkFull();
}

bool HostSession::tick(Clock::time_point now)
{
    std::unique_lock lock(m_lock);

    if (m_pacer)
    {
        m_pacer->check(now);
    }

    if (now - m_checked < milliseconds(400))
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
    else if (stillThere(m_desktop.sessionState(), letGo, now))
    {
        holdLocal();
        return true;
    }

    lock.lock();
    return m_reason.empty();
}

// Not before the viewer does something, which it can't until its person made sure that this is the machine: until then
// the two compare a code.
void HostSession::holdLocal()
{
    if (!m_opt.hold || m_opt.scope != Scope::Control || !m_controls)
    {
        return;
    }

    bool there = false;

    {
        const std::lock_guard lock(m_lock);
        there = !m_released;
    }

    const bool want = there && m_holdWish && !m_macroPaused;
    LocalInput now = LocalInput::Free;

    if (want || m_holding)
    {
        now = m_desktop.holdLocal(want);
    }

    m_holding = want;

    if (!want && m_holds == LocalInput::Cannot)
    {
        now = LocalInput::Cannot; // it still can't
    }

    if (std::exchange(m_holds, now) == now)
    {
        return;
    }

    send(M::Held
    {
        now
    });

    if (m_events.held)
    {
        m_events.held(now);
    }
}

bool HostSession::stillThere(SessionState s, bool letGo, Clock::time_point now)
{
    if (m_opt.unattended)
    {
        // unknown for a moment while somebody signs in or out
        if (letGo)
        {
            m_desktop.releaseAll();
        }

        if (s != SessionState::Unknown)
        {
            m_knownAt = now;
        }

        if (now - m_knownAt < std::chrono::seconds(5))
        {
            return true;
        }

        end("session-moved");
        return false;
    }

    const bool back = s == SessionState::Active && std::exchange(m_owesRelease, false);

    if (s == SessionState::Secure)
    {
        m_owesRelease = true; // the system's own prompt: what was held is released behind it
    }

    if (letGo || back || s == SessionState::Secure)
    {
        m_desktop.releaseAll();
    }

    if (s == SessionState::Active || s == SessionState::Secure)
    {
        return true;
    }

    end("locked");
    return false;
}

void HostSession::finish()
{
    m_desktop.holdLocal(false); // first of all
    stopMacro("ended");
    m_desktop.stopCapture();

    if (m_pointer.apart)
    {
        m_desktop.pointerApart({});
    }

    m_desktop.releaseAll();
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

        summary = m_summary;
        m_slot.reset();
    }

    if (live)
    {
        send(M::Bye
        {
            summary.reason
        });
    }

    m_link->close();
    stopMacro("ended"); // and one more time, for what was on its way while the link closed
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
        m_tiles = keeps ? Codec::KeptTiles : Codec::Tiles;
        m_codec = *common == Codec::Tiles ? m_tiles : *common;
        m_viewerFps = std::min(m.fps, m_opt.maxFps);
        m_state = State::Live;
        m_joined = Clock::now();
        const auto displays = m_desktop.displays();
        const auto primary = std::find_if(displays.begin(), displays.end(),
                                          [](const Display& d)
                                          {
                                              return d.primary;
                                          });
        m_select = primary == displays.end() ? 0 : int(primary - displays.begin());
    }

    m_wake.notify_all();

    if (m_events.live)
    {
        m_events.live();
    }
}

// Input in a view session is refused here, whatever the viewer sends.
void HostSession::on(const InputEvent& e)
{
    if (m_opt.scope != Scope::Control)
    {
        if (!m_toldViewOnly.exchange(true))
        {
            send(M::Notice
            {
                "view-only"
            });
        }

        return;
    }

    if (m_macroRunning || !usable())
    {
        return;
    }

    m_controls = true;

    if (attends(e))
    {
        return;
    }

    std::string why;

    if (e.kind == InputEvent::Kind::Move)
    {
        steered(e.x, e.y); // first: the system may tell of it before inject() is back
    }

    if (!m_desktop.inject(e, &why))
    {
        return answer(M::Notice
        {
            "input-refused"
        });
    }

    const std::lock_guard lock(m_lock);

    if (e.kind == InputEvent::Kind::Key && e.down)
    {
        ++m_summary.keys;
    }

    if (e.kind == InputEvent::Kind::Button && e.down)
    {
        ++m_summary.clicks;
    }

    if (e.kind != InputEvent::Kind::Text)
    {
        return;
    }

    const auto matches = [](char c)
    {
        return (c & 0xC0) != 0x80;
    };

    m_summary.characters += int(std::count_if(e.text.begin(), e.text.end(), matches));
}

void HostSession::on(const M::Ack& m)
{
    {
        const std::lock_guard lock(m_lock);

        if (m_pacer)
        {
            m_pacer->acknowledged(m.frame, Clock::now());
        }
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
        m_viewerFps = std::min(m.fps, m_opt.maxFps);

        if (m_pacer)
        {
            m_pacer->limit(m_viewerFps);
        }
    }

    m_wake.notify_all();
}

void HostSession::on(const M::NeedKey&)
{
    const std::lock_guard lock(m_lock);
    m_needKey = true;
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
    stopMacro("ended-by-viewer");
}

void HostSession::on(const M::Bye&)
{
    end("ended-by-viewer");
}

void HostSession::on(const M::PlayMacro& m)
{
    if (m_opt.scope != Scope::Control || !m_opt.macros)
    {
        return answer(M::Notice
        {
            "macros-off"
        });
    }

    if (m_macroRunning)
    {
        return answer(M::Notice
        {
            "macro-busy"
        });
    }

    m_controls = true;
    std::string why;
    auto macro = fleet::Macro::parse(m.json, &why);

    if (!macro || std::size_t(macro->display) >= m_desktop.displays().size())
    {
        return answer(M::Notice
        {
            "macro-invalid"
        });
    }

    stopMacro("replaced"); // joins the thread of the last one
    const std::lock_guard lock(m_macroLock);
    m_desktop.releaseAll();
    const auto tell = [this](const MacroPlayer::Progress& p)
    {
        m_macroPaused = p.running && p.paused; // it waits for the person there, who needs the mouse to go on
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
    };

    {
        // Made and announced in one step under the session's lock: an end either is seen here or finds the player.
        const std::scoped_lock both(m_lock, m_playerLock);

        if (!m_reason.empty())
        {
            return;
        }

        m_player = std::make_shared<MacroPlayer>(m_desktop, tell);
        m_macroRunning = true;
    }

    auto work = [this, tell, player = m_player, macro = std::move(*macro)]
    {
        const MacroPlayer::Progress progress = player->play(macro);

        {
            const std::lock_guard counts(m_lock);
            m_summary.characters += progress.characters;
            m_summary.keys += progress.keys;
            m_summary.clicks += progress.clicks;
        }

        m_macroRunning = false;
        tell(progress);
    };

    m_macroThread = std::thread(std::move(work));
}

void HostSession::stopMacro(const std::string& reason)
{
    const std::lock_guard lock(m_macroLock);
    signalMacro(reason);

    if (m_macroThread.joinable())
    {
        m_macroThread.join();
    }

    const std::lock_guard quick(m_playerLock);
    m_player.reset();
}

void HostSession::signalMacro(const std::string& reason)
{
    const std::lock_guard lock(m_playerLock);

    if (m_player)
    {
        m_player->stop(reason);
    }
}

bool HostSession::usable()
{
    return m_opt.unattended || m_desktop.sessionState() == SessionState::Active;
}

bool HostSession::attends(const InputEvent& e)
{
    constexpr std::uint16_t kDelete = 0x4C;
    constexpr std::uint16_t kLeftCtrl = 0xE0;
    constexpr std::uint16_t kLeftAlt = 0xE2;
    constexpr std::uint16_t kRight = 4;

    if (!m_opt.attention || e.kind != InputEvent::Kind::Key)
    {
        return false;
    }

    if (e.down)
    {
        m_down.insert(e.usage);
    }
    else
    {
        m_down.erase(e.usage);
    }

    const auto held = [this](std::uint16_t left)
    {
        return m_down.contains(left) || m_down.contains(left + kRight);
    };

    if (e.usage != kDelete || !e.down || !held(kLeftCtrl) || !held(kLeftAlt))
    {
        return false;
    }

    m_desktop.releaseAll(); // the screen that comes gets no half of it
    m_opt.attention();
    return true;
}

void HostSession::resumeMacro()
{
    const std::lock_guard lock(m_playerLock);

    if (m_player)
    {
        m_player->resume();
    }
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

        if (p.look)
        {
            m_pointer.look = std::move(p.look);
        }

        m_pointer.now = { p.visible, p.x, p.y, nullptr };
        m_pointer.moved = true;
    }

    m_wake.notify_all();
}

void HostSession::steered(double x, double y)
{
    const std::lock_guard lock(m_lock);
    m_pointer.told.x = x;
    m_pointer.told.y = y;
    m_pointer.steered = Clock::now();
}

Clock::time_point HostSession::pointerDue() const
{
    const Pointing& pointing = m_pointer;

    if (!pointing.apart || m_state != State::Live)
    {
        return Clock::time_point::max();
    }

    if (pointing.look || (pointing.moved && pointing.now.visible != pointing.told.visible))
    {
        return pointing.next;
    }

    return pointing.moved ? std::max(pointing.next, pointing.steered + kSteering) : Clock::time_point::max();
}

void HostSession::sendPointer(Clock::time_point now)
{
    std::shared_ptr<const Pointer::Look> look;
    std::optional<M::PointerAt> at;

    {
        const std::lock_guard lock(m_lock);

        if (pointerDue() > now)
        {
            return;
        }
    }

    const bool shown = usable(); // while pictures are held back, so is this
    {
        const std::lock_guard lock(m_lock);
        Pointing& pointing = m_pointer;
        pointing.next = now + (shown && !linkFull() ? kPointerEvery : milliseconds(100));

        if (!shown || linkFull())
        {
            return;
        }

        look = std::exchange(pointing.look, nullptr);
        const bool steering = now < pointing.steered + kSteering;

        const bool moved =
            !steering && std::hypot(pointing.now.x - pointing.told.x, pointing.now.y - pointing.told.y) > kSamePlace;
        if (pointing.moved && (moved || pointing.now.visible != pointing.told.visible))
        {
            const Pointer& place = steering ? pointing.told : pointing.now;
            at = M::PointerAt
            {
                pointing.now.visible,
                place.x,
                place.y
            };

            pointing.told = { at->visible, at->x, at->y, nullptr };
        }

        if (!steering)
        {
            pointing.moved = false;
        }
    }

    if (const auto pack = look ? PointerPack::pack(*look) : std::nullopt)
    {
        send(*pack);
    }

    if (at)
    {
        send(*at);
    }
}

// Called by the capture. An unsent picture is replaced, and what changed in it is added to what changed since.
void HostSession::offer(Frame f)
{
    {
        const std::lock_guard lock(m_lock);

        if (m_slot && !f.dirty.empty())
        {
            if (m_slot->dirty.empty())
            {
                f.dirty.clear();
            }
            else
            {
                f.dirty.insert(f.dirty.end(), m_slot->dirty.begin(), m_slot->dirty.end());
            }
        }

        if (f.dirty.size() > 256)
        {
            f.dirty.clear();
        }

        m_slot = std::move(f);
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
        m_slot.reset();
        m_needKey = true;
        m_pacer = std::make_unique<Pacer>(m_viewerFps, m_codec == Codec::H264);
        fps = m_opt.maxFps;

        if (!m_lighter)
        {
            fps = m_viewerFps; // else it may ask for more again later
        }

        m_pointer = {};
    }

    const auto sink = [this](Pointer p)
    {
        pointed(std::move(p));
    };

    const bool apart = m_lighter && m_desktop.pointerApart(sink);
    {
        const std::lock_guard lock(m_lock);
        m_pointer.apart = apart;
    }

    m_last.reset();
    m_encoder = Codecs::encoder(m_codec);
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

    if (m_encoder && m_desktop.startCapture(display, fps, offerFrame, &why))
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
    welcome.scope = m_opt.scope;
    welcome.macros = m_opt.macros && m_opt.scope == Scope::Control;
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
        welcome.pointerApart = m_pointer.apart;
    }

    send(welcome);
}

void HostSession::sendPicture(Clock::time_point now)
{
    auto due = takeDue(now);

    // looked at again for every picture, not only now and then
    if (!due || !usableOrKeyNext())
    {
        return;
    }

    Frame& frame = due->frame;
    const Pacer::Quality& quality = due->quality;
    m_last = frame.image;

    if (quality.scale < 1)
    {
        shrink(&frame, quality.scale);
    }

    if (!frame.image)
    {
        return end("capture");
    }

    const double pixels = double(frame.image->width()) * frame.image->height() / (1920.0 * 1080);
    m_encoder->configure({ int(quality.bitrate * std::clamp(pixels, 0.5, 2.5)), quality.fps });
    std::string why;
    const auto encoded = m_encoder->encode(frame, due->key, &why);

    // locked while it was encoded: the viewer does not get it, so the next must stand alone
    if (!usableOrKeyNext())
    {
        return;
    }

    if (encoded && !encoded->data.empty())
    {
        return sendPacket(*encoded, frame.captured);
    }

    if (encoded)
    {
        return; // nothing visible changed
    }

    if (m_codec != Codec::H264)
    {
        return end("capture");
    }

    goOnWithTiles();
}

std::optional<HostSession::DuePicture> HostSession::takeDue(Clock::time_point now)
{
    const std::lock_guard lock(m_lock);

    if (m_state != State::Live || !m_pacer || !m_pacer->maySend(now) || linkFull())
    {
        return std::nullopt;
    }

    DuePicture due;
    due.quality = m_pacer->quality();
    due.key = m_needKey;

    if (m_slot)
    {
        due.frame = std::move(*m_slot);
        m_slot.reset();
        m_touchUps = m_codec == Codec::H264 ? 3 : 0;
    }
    else if (m_last && (due.key || (m_touchUps > 0 && now >= m_pacer->nextAt() + milliseconds(100))))
    {
        // an idle screen: a key frame that was asked for, or a sharper copy of the last picture
        due.frame.image = m_last;
        due.frame.captured = now;
        m_touchUps = std::max(0, m_touchUps - 1); // none is left when a key frame was asked for
    }
    else
    {
        return std::nullopt;
    }

    m_needKey = false;
    m_pacer->began(now);
    return due;
}

bool HostSession::usableOrKeyNext()
{
    if (usable())
    {
        return true;
    }

    const std::lock_guard lock(m_lock);
    m_needKey = true;
    return false;
}

void HostSession::shrink(Frame* frame, double scale)
{
    const int width = std::max(2, int(frame->image->width() * scale) & ~1);
    const int height = std::max(2, int(frame->image->height() * scale) & ~1);
    frame->image = Picture::scaled(*frame->image, width, height);
    frame->dirty.clear();
}

void HostSession::goOnWithTiles()
{
    const std::lock_guard lock(m_lock);
    m_codec = m_tiles;
    m_encoder = Codecs::encoder(m_tiles);
    m_pacer = std::make_unique<Pacer>(m_viewerFps, false);
    m_needKey = true;
}

void HostSession::sendPacket(const Packet& p, Clock::time_point captured)
{
    if (p.data.size() > M::kMaxVideo)
    {
        return end("capture");
    }

    const std::uint32_t frame = ++m_frame;

    {
        const std::lock_guard lock(m_lock);
        m_pacer->sent(frame, Clock::now());
        ++m_summary.frames;
    }

    const auto stamp =
        std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(captured.time_since_epoch()).count());
    for (std::size_t at = 0; at < p.data.size(); at += M::kChunk)
    {
        send(M::Video
        {
            frame,
            p.codec,
            p.key,
            p.width,
            p.height,
            stamp,
            std::uint32_t(p.data.size()),
            std::uint32_t(at),
            std::string_view(p.data).substr(at, M::kChunk)
        });
    }
}

} // namespace updraft::desk
