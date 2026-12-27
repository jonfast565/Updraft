#include "updraft/desk/HostSession.h"

#include "updraft/desk/PointerPack.h"
#include "updraft/fleet/DesktopGrant.h"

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

    m_thread = std::thread(
        [this]
        {
            run();
        });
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

    m_desktop.onEnded(
        [this](const std::string& reason)
        {
            end(reason);
        });

    {
        const std::lock_guard lock(m_lock);

        if (!m_reason.empty())
        {
            return false;
        }

        m_state = State::Waiting;
        m_began = m_knownAt = Clock::now();
    }

    Link::Events e;
    e.opened = [this]
    {
        opened();
    };

    e.received = [this](const std::string& m)
    {
        received(m);
    };

    e.closed = [this](const std::string&)
    {
        end("disconnected");
    };

    m_link->open(std::move(e));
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
            m_wake.wait_until(lock, until,
                              [this]
                              {
                                  return !m_reason.empty() || m_select || pictureDue(Clock::now()) ||
                                         pointerDue() <= Clock::now();
                              });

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

    const bool expired = live && now - m_joined > m_opt.longest, late = !live && now - m_began > m_opt.joinWithin;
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

// Not before the viewer does something, which it can't until its person made sure that this is the machine: until then the two compare a code.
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
    { // unknown for a moment while somebody signs in or out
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
    Summary s;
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

        s = m_summary;
        m_slot.reset();
    }

    if (live)
    {
        send(M::Bye
        {
            s.reason
        });
    }

    m_link->close();
    stopMacro("ended"); // and one more time, for what was on its way while the link closed
    m_desktop.releaseAll();
    m_desktop.close();

    if (m_events.ended && !m_silent)
    {
        m_events.ended(s);
    }
}

// ---------- the link's thread ----------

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

    const auto m = Wire::decode(*plain);

    if (!m)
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
        if ((m_state == State::Live) == std::holds_alternative<M::Ready>(*m))
        {
            m_reason = "protocol";
            m_wake.notify_all();
            return;
        }
    }

    std::visit(
        [this](const auto& x)
        {
            on(x);
        },
        *m);
}

void HostSession::on(const M::Ready& m)
{
    const auto codecs = m_anyCodec && m.lighter ? Codecs::encoders(true) : m_opt.codecs;
    const auto common = std::find_if(codecs.begin(), codecs.end(),
                                     [&](Codec c)
                                     {
                                         return std::find(m.codecs.begin(), m.codecs.end(), c) != m.codecs.end();
                                     });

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

    if (e.kind == InputEvent::Kind::Text)
    {
        m_summary.characters += int(std::count_if(e.text.begin(), e.text.end(),
                                                  [](char c)
                                                  {
                                                      return (c & 0xC0) != 0x80;
                                                  }));
    }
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
        const auto e = m_trail.follow(m.display, step);

        if (!e)
        {
            return end("protocol");
        }

        on(*e);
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

    m_macroThread = std::thread(
        [this, tell, player = m_player, macro = std::move(*macro)]
        {
            const MacroPlayer::Progress p = player->play(macro);

            {
                const std::lock_guard counts(m_lock);
                m_summary.characters += p.characters;
                m_summary.keys += p.keys;
                m_summary.clicks += p.clicks;
            }

            m_macroRunning = false;
            tell(p);
        });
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
    constexpr std::uint16_t kDelete = 0x4C, kLeftCtrl = 0xE0, kLeftAlt = 0xE2, kRight = 4;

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

// ---------- the pointer ----------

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
    const Pointing& p = m_pointer;

    if (!p.apart || m_state != State::Live)
    {
        return Clock::time_point::max();
    }

    if (p.look || (p.moved && p.now.visible != p.told.visible))
    {
        return p.next;
    }

    return p.moved ? std::max(p.next, p.steered + kSteering) : Clock::time_point::max();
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
        Pointing& p = m_pointer;
        p.next = now + (shown && !linkFull() ? kPointerEvery : milliseconds(100));

        if (!shown || linkFull())
        {
            return;
        }

        look = std::exchange(p.look, nullptr);
        const bool steering = now < p.steered + kSteering;

        const bool moved = !steering && std::hypot(p.now.x - p.told.x, p.now.y - p.told.y) > kSamePlace;
        if (p.moved && (moved || p.now.visible != p.told.visible))
        {
            const Pointer& place = steering ? p.told : p.now;
            at = M::PointerAt
            {
                p.now.visible,
                place.x,
                place.y
            };

            p.told = { at->visible, at->x, at->y, nullptr };
        }

        if (!steering)
        {
            p.moved = false;
        }
    }

    if (const auto m = look ? PointerPack::pack(*look) : std::nullopt)
    {
        send(*m);
    }

    if (at)
    {
        send(*at);
    }
}

// ---------- pictures ----------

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

    const bool apart = m_lighter && m_desktop.pointerApart(
                                        [this](Pointer p)
                                        {
                                            pointed(std::move(p));
                                        });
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
    if (m_encoder && m_desktop.startCapture(
                         display, fps,
                         [this](Frame f)
                         {
                             offer(std::move(f));
                         },
                         &why))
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
    M::Welcome w;
    w.scope = m_opt.scope;
    w.macros = m_opt.macros && m_opt.scope == Scope::Control;
    w.backend = m_desktop.backend();
    w.displays = m_desktop.displays();

    if (w.displays.size() > 16)
    {
        w.displays.resize(16);
    }

    {
        const std::lock_guard lock(m_lock);
        const auto left = m_opt.longest - (Clock::now() - m_joined);
        w.seconds =
            std::uint32_t(std::max<std::int64_t>(0, std::chrono::duration_cast<std::chrono::seconds>(left).count()));
        w.display = m_display;
        w.lighter = m_lighter;
        w.pointerApart = m_pointer.apart;
    }

    send(w);
}

void HostSession::sendPicture(Clock::time_point now)
{
    Frame f;
    Pacer::Quality q;
    bool key = false;

    {
        const std::lock_guard lock(m_lock);

        if (m_state != State::Live || !m_pacer || !m_pacer->maySend(now) || linkFull())
        {
            return;
        }

        q = m_pacer->quality();
        key = m_needKey;

        if (m_slot)
        {
            f = std::move(*m_slot);
            m_slot.reset();
            m_touchUps = m_codec == Codec::H264 ? 3 : 0;
        }
        else if (m_last && (key || (m_touchUps > 0 && now >= m_pacer->nextAt() + milliseconds(100))))
        {
            f.image = m_last; // an idle screen: a key frame that was asked for, or a sharper copy of the last picture
            f.captured = now;
            --m_touchUps;
        }
        else
        {
            return;
        }

        m_needKey = false;
        m_pacer->began(now);
    }

    if (!usable())
    { // looked at again for every picture, not only now and then
        const std::lock_guard lock(m_lock);
        m_needKey = true;
        return;
    }

    m_last = f.image;

    if (q.scale < 1)
    {
        const int w = std::max(2, int(f.image->width() * q.scale) & ~1),
                  h = std::max(2, int(f.image->height() * q.scale) & ~1);
        f.image = Picture::scaled(*f.image, w, h);
        f.dirty.clear();
    }

    if (!f.image)
    {
        return end("capture");
    }

    const double pixels = double(f.image->width()) * f.image->height() / (1920.0 * 1080);
    m_encoder->configure({ int(q.bitrate * std::clamp(pixels, 0.5, 2.5)), q.fps });
    std::string why;
    const auto p = m_encoder->encode(f, key, &why);

    if (!usable())
    { // locked while it was encoded: the viewer does not get it, so the next must stand alone
        const std::lock_guard lock(m_lock);
        m_needKey = true;
        return;
    }

    if (p && !p->data.empty())
    {
        return sendPacket(*p, f.captured);
    }

    if (p)
    {
        return; // nothing visible changed
    }

    if (m_codec != Codec::H264)
    {
        return end("capture");
    }

    const std::lock_guard lock(m_lock); // the system's encoder gave up: go on without it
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
