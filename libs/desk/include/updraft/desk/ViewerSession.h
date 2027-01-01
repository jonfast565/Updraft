// +--------------------------------------------------------------------------------------------------+
// | File:        ViewerSession.h                                                                     |
// | Description: The console's side of one session.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/desk/Channel.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Decoder.h"
#include "updraft/desk/Frame.h"
#include "updraft/desk/Link.h"
#include "updraft/desk/Messages.h"
#include "updraft/desk/Packet.h"
#include "updraft/desk/Trail.h"
#include "updraft/desk/ViewerSound.h"
#include "updraft/desk/Wire.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace updraft::desk
{

// The console's side of one session. It checks which machine answered before anything is sent to it, decodes the
// pictures and sends input. Events come on the session's threads.
class UPDRAFT_DESK_EXPORT ViewerSession
{
public:
    struct Options
    {
        std::string session;
        std::string machineId;
        Handshake::KeyPair keys; // the one the grant names
        std::string expectedKey; // the machine's, when it is known whose it is; "" = it isn't: see confirm()
        int fps = 60;
        bool lighter = false;      // asks for a session with less data; the machine does what it can of it
        std::vector<Codec> codecs; // empty = Codecs::decoders()
        std::function<std::shared_ptr<sound::SoundDevices>()> sound; // empty: this computer's
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);
    };

    struct Shown
    {
        ImagePtr image;
        std::uint32_t frame = 0;
        Codec codec = Codec::Tiles;
        std::uint64_t captured = 0; // Messages::Video::captured
    };

    struct Events
    {
        // What answered: its key, and the six digits the machine's own screen shows too. `known`: it is the expected
        // key. If not, anyone between the two could have answered, so nothing is typed there until confirm().
        std::function<void(const std::string& machineKey, const std::string& code, bool known)> answered;
        std::function<void(const Messages::Welcome&)> welcome; // and again after select()
        std::function<void(const Shown&)> picture;             // the newest; older ones may be left out
        // Only from a machine whose Welcome says pointerApart: how its pointer looks, and where it went by itself.
        std::function<void(const std::shared_ptr<const Pointer::Look>&)> pointerLook;
        std::function<void(const Messages::PointerAt&)> pointerAt;
        std::function<void(const std::string& code)> notice;
        std::function<void(const Messages::MacroState&)> macro;
        std::function<void(LocalInput)>
            held; // the person's own mouse and keyboard there; nothing until something was done
        std::function<void(bool)> controlled; // control was taken, or is given back; the answer to control()
        std::function<void()> sound;          // see sound(): something changed
        // Once, unless the session is destroyed first: the machine's reason, or disconnected, tampered, protocol,
        // not-the-machine (a bad signature), key-changed (another key than the expected one).
        std::function<void(const std::string& reason)> ended;
    };

    // A machine sends at most Pacer's window ahead of the acknowledgements (twice that when it
    // changes displays); more than this is not one keeping to that.
    static constexpr std::size_t kMaxWaiting = 64;
    static constexpr std::size_t kMaxWaitingBytes = 160 * 1024 * 1024;

    struct Stats
    {
        double fps = 0;
        double roundTripMs = 0;
        double megabits = 0;
    };

    ViewerSession(std::unique_ptr<Link> link, Options options, Events events);
    ~ViewerSession();
    ViewerSession(const ViewerSession&) = delete;
    ViewerSession& operator=(const ViewerSession&) = delete;

    void start();
    void end(); // any thread

    // Someone made sure that this is the machine (the same code on both screens, or its key's fingerprint). Until then
    // send() and playMacro() do nothing, unless the key was the expected one.
    void confirm() { m_trusted = true; }

    bool trusted() const { return m_trusted; }

    void send(const InputEvent& e); // moves are merged to one a frame; the rest never are
    void setWatched(bool on);       // nobody looks: one picture a second will do

    void select(int display)
    {
        post(Messages::Select
        {
            display
        });
    }

    void playMacro(const std::string& json)
    {
        if (m_trusted)
        {
            post(Messages::PlayMacro
            {
                json
            });
        }
    }

    void holdLocal(bool on)
    {
        if (m_trusted)
        {
            post(Messages::Hold
            {
                on
            });
        }
    }

    void control(bool take) // input counts only from the machine's yes until it is given back
    {
        if (m_trusted)
        {
            post(Messages::Control
            {
                take
            });
        }
    }

    void stopMacro() { post(Messages::StopMacro{}); }

    // Nothing goes on there before trusted().
    ViewerSound& sound() { return *m_sound; }

    Stats stats() const;

private:
    void makeSound();
    void received(const std::string& message);
    void hello(const std::string& message);
    void on(const Messages::Video& m);
    void on(const Messages::Welcome& m);
    void on(const Messages::PointerLook& m);

    void on(const Messages::PointerAt& m)
    {
        if (m_events.pointerAt)
        {
            m_events.pointerAt(m);
        }
    }

    void on(const Messages::Pong& m);

    void on(const Messages::Notice& m)
    {
        if (m_events.notice)
        {
            m_events.notice(m.code);
        }
    }

    void on(const Messages::MacroState& m)
    {
        if (m_events.macro)
        {
            m_events.macro(m);
        }
    }

    void on(const Messages::Held& m)
    {
        if (m_events.held)
        {
            m_events.held(m.state);
        }
    }

    void on(const Messages::Controlled& m)
    {
        if (m_events.controlled)
        {
            m_events.controlled(m.on);
        }
    }

    void on(const Messages::SoundOffer& m) { m_sound->on(m); }

    void on(const Messages::SoundState& m) { m_sound->on(m); }

    void on(const Messages::Sound& m) { m_sound->on(m); }

    void on(const Messages::Bye& m) { stop(m.reason.empty() ? "ended" : m.reason); }

    template <class T>
    void on(const T&)
    {
        stop("protocol");
    } // only a viewer sends these

    void run(); // decoding, merged moves, pings
    void work(Clock::time_point now);
    void decode(std::uint32_t frame, const Packet& p, std::uint64_t captured);
    void stop(const std::string& reason);
    void post(const Wire::Any& m);
    void seal(const Wire::Any& m); // with m_sendLock held, as are the next two
    void sendMove(Clock::time_point now, std::uint32_t ack = 0);
    void addStep(const InputEvent& move, Clock::time_point now); // to the way that waits to go out
    void acknowledge(std::uint32_t frame);
    std::chrono::milliseconds moveEvery() const;

    struct Pending
    {
        std::uint32_t frame;
        Packet packet;
        std::uint64_t captured;
    };

    std::unique_ptr<Link> m_link;
    Options m_opt;
    Events m_events;

    mutable std::mutex m_sendLock;
    std::optional<Handshake::Keys> m_secure;
    std::optional<InputEvent> m_move; // the newest move, not sent yet
    Clock::time_point m_moveSent{};
    // the machine takes Moves and Pace
    bool m_light = false;
    bool m_watched = true;
    std::vector<std::pair<int, int>> m_steps; // the way to m_move, when it does
    Trail m_trail;

    mutable std::mutex m_lock;
    std::condition_variable m_wake;
    std::string m_reason;
    std::deque<Pending> m_queue;
    std::size_t m_queuedBytes = 0;
    std::optional<Pending> m_partial; // link thread only
    Clock::time_point m_heard{};
    Clock::time_point m_pinged{};
    Clock::time_point m_counted{};
    std::uint32_t m_frames = 0;
    std::uint64_t m_bytes = 0;
    Stats m_stats;

    std::unique_ptr<Decoder> m_decoder; // the session's thread only
    Codec m_codec = Codec::Tiles;
    bool m_waitingForKey = false;
    std::atomic<bool> m_silent{ false };
    std::atomic<bool> m_trusted{ false };
    std::unique_ptr<ViewerSound> m_sound;
    base::ThreadHandle m_thread;
};

} // namespace updraft::desk
