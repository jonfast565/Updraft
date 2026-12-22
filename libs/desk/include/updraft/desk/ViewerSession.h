#pragma once
#include "updraft/desk/Channel.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Link.h"
#include "updraft/desk/Wire.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace updraft::desk {

// The console's side of one session. It checks which machine answered before anything is sent to it, decodes the
// pictures and sends input. Events come on the session's threads.
class UPDRAFT_DESK_EXPORT ViewerSession {
public:
    struct Options {
        std::string session, machineId;
        Handshake::KeyPair keys;                // the one the grant names
        std::string pinnedKey;                  // the machine's key from an earlier session; "" = none: see confirm()
        int fps = 60;
        std::vector<Codec> codecs;              // empty = Codecs::decoders()
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);
    };
    struct Shown {
        ImagePtr image;
        std::uint32_t frame = 0;
        Codec codec = Codec::Tiles;
        std::uint64_t captured = 0;             // Messages::Video::captured
    };
    struct Events {
        // What answered: its key, and the six digits the machine's own screen shows too. `known`: it is the pinned key. If
        // not, anyone between the two could have answered, so nothing is typed there until confirm().
        std::function<void(const std::string &machineKey, const std::string &code, bool known)> answered;
        std::function<void(const Messages::Welcome &)> welcome;   // and again after select()
        std::function<void(const Shown &)> picture;               // the newest; older ones may be left out
        std::function<void(const std::string &code)> notice;
        std::function<void(const Messages::MacroState &)> macro;
        // Once, unless the session is destroyed first: the machine's reason, or disconnected, tampered, protocol,
        // not-the-machine (a bad signature), key-changed (the key differs from the pinned one).
        std::function<void(const std::string &reason)> ended;
    };
    // A machine sends at most Pacer's window ahead of the acknowledgements (twice that when it
    // changes displays); more than this is not one keeping to that.
    static constexpr std::size_t kMaxWaiting = 64;
    static constexpr std::size_t kMaxWaitingBytes = 160 * 1024 * 1024;
    struct Stats { double fps = 0, roundTripMs = 0, megabits = 0; };

    ViewerSession(std::unique_ptr<Link> link, Options options, Events events);
    ~ViewerSession();
    ViewerSession(const ViewerSession &) = delete;
    ViewerSession &operator=(const ViewerSession &) = delete;

    void start();
    void end();                                 // any thread
    // Someone made sure that this is the machine (the same code on both screens, or its key's fingerprint). Until then
    // send() and playMacro() do nothing, unless the key was pinned.
    void confirm() { m_trusted = true; }
    bool trusted() const { return m_trusted; }
    void send(const InputEvent &e);             // moves are merged to one a frame; the rest never are
    void select(int display) { post(Messages::Select{display}); }
    void playMacro(const std::string &json) { if (m_trusted) post(Messages::PlayMacro{json}); }
    void stopMacro() { post(Messages::StopMacro{}); }
    Stats stats() const;
    std::string changedKey() const;             // after key-changed: the key that answered

private:
    void received(const std::string &message);
    void hello(const std::string &message);
    void on(const Messages::Video &m);
    void on(const Messages::Welcome &m) { if (m_events.welcome) m_events.welcome(m); }
    void on(const Messages::Pong &m);
    void on(const Messages::Notice &m) { if (m_events.notice) m_events.notice(m.code); }
    void on(const Messages::MacroState &m) { if (m_events.macro) m_events.macro(m); }
    void on(const Messages::Bye &m) { stop(m.reason.empty() ? "ended" : m.reason); }
    template <class T> void on(const T &) { stop("protocol"); }   // only a viewer sends these

    void run();                                 // decoding, merged moves, pings
    void work(Clock::time_point now);
    void decode(std::uint32_t frame, const Packet &p, std::uint64_t captured);
    void stop(const std::string &reason);
    void post(const Wire::Any &m);
    void seal(const Wire::Any &m);              // with m_sendLock held, as is the next
    void sendMove(Clock::time_point now);

    struct Pending { std::uint32_t frame; Packet packet; std::uint64_t captured; };

    std::unique_ptr<Link> m_link;
    Options m_opt;
    Events m_events;

    mutable std::mutex m_sendLock;
    std::optional<Handshake::Keys> m_secure;
    std::optional<InputEvent> m_move;           // the newest move, not sent yet
    Clock::time_point m_moveSent{};

    mutable std::mutex m_lock;
    std::condition_variable m_wake;
    std::string m_reason, m_changedKey;
    std::deque<Pending> m_queue;
    std::size_t m_queuedBytes = 0;
    std::optional<Pending> m_partial;           // link thread only
    Clock::time_point m_heard{}, m_pinged{}, m_counted{};
    std::uint32_t m_frames = 0;
    std::uint64_t m_bytes = 0;
    Stats m_stats;

    std::unique_ptr<Decoder> m_decoder;         // the session's thread only
    Codec m_codec = Codec::Tiles;
    bool m_waitingForKey = false;
    std::atomic<bool> m_silent{false}, m_trusted{false};
    std::thread m_thread;
};

} // namespace updraft::desk
