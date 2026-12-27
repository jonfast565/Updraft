// +--------------------------------------------------------------------------------------------------+
// | File:        HostSession.h                                                                       |
// | Description: The machine's side of one session: it proves which machine it is, shows the screen  |
// |              to the holder of the grant's key, and lets input through only when the grant and    |
// |              the owner both say control.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Channel.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/Encoder.h"
#include "updraft/desk/Link.h"
#include "updraft/desk/MacroPlayer.h"
#include "updraft/desk/Messages.h"
#include "updraft/desk/Pacer.h"
#include "updraft/desk/Packet.h"
#include "updraft/desk/Trail.h"
#include "updraft/desk/Wire.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>

namespace updraft::desk
{

// The machine's side of one session: it proves which machine it is, shows the screen to the holder of the grant's key,
// and lets input through only when the grant and the owner both say control. Whatever ends it, held keys and buttons
// are released first. Everything runs on its own threads; events come on them too.
class UPDRAFT_DESK_EXPORT HostSession
{
public:
    struct Options
    {
        std::string session;
        std::string viewerKey;
        std::string machineId;
        Scope scope = Scope::View; // the grant's; the agent already checked it against the owner's settings
        bool macros = false;       // the owner allows macros (they also need Control)
        int maxFps = 60;
        bool hold =
            // from the viewer's first input on, the person's own mouse and keyboard do nothing (Desktop::holdLocal)
            false;
        bool unattended = false; // goes on at the sign-in screen, a locked screen and the system's own prompts
        std::function<void()>
            attention; // Ctrl+Alt+Del, where only the system itself can press it; empty: keys like any others
        std::chrono::milliseconds longest = std::chrono::minutes(30);
        std::vector<Codec> codecs;                                        // empty = Codecs::encoders()
        std::chrono::milliseconds joinWithin = std::chrono::minutes(2);   // for the viewer to appear
        std::chrono::milliseconds quietRelease = std::chrono::seconds(4); // no word from the viewer: let go of its keys
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);    // and then end
    };

    // From the agent, which holds the machine's key (DeskBroker::sign).
    struct Identity
    {
        std::string machineKey;
        std::string signature;
    };

    struct Summary
    {
        std::string reason; // ended-here, ended-by-viewer, expired, locked, disconnected, tampered, ...
        int seconds = 0;    // from when the viewer joined
        int keys = 0;
        int clicks = 0;
        int characters = 0;
        std::uint32_t frames = 0;
    };

    struct Events
    {
        std::function<void()> live;                              // the viewer proved it holds the key
        std::function<void(const MacroPlayer::Progress&)> macro; // a macro the viewer plays in the session
        std::function<void(LocalInput)> held;                    // the person's own mouse and keyboard, at each change
        std::function<void(const Summary&)> ended;               // once, unless the session is destroyed first
    };

    HostSession(Desktop& desktop, Options options, Events events);
    ~HostSession();
    HostSession(const HostSession&) = delete;
    HostSession& operator=(const HostSession&) = delete;

    const std::string& publicKey() const { return m_keys.publicKey; }

    std::string code() const { return m_code; } // six digits, known before the viewer joins

    // The agent signs publicKey() before this, and with it gives the ticket the link needs.
    void start(Identity identity, std::unique_ptr<Link> link);
    void end(const std::string& reason); // any thread
    void resumeMacro();                  // the person chose Continue

private:
    enum class State
    {
        Idle,
        Opening,
        Waiting,
        Live,
        Ending
    };

    // A picture whose turn it is, and how it is to be sent.
    struct DuePicture
    {
        Frame frame;
        Pacer::Quality quality;
        bool key = false;
    };

    void run(); // the session's thread: getting ready, pictures, limits
    bool prepare();
    void loop();
    void finish();
    bool tick(Clock::time_point now);                                   // the limits; false when the session is over
    void holdLocal();                                                   // as long as somebody controls it and is there
    bool stillThere(SessionState s, bool letGo, Clock::time_point now); // ends it where it may not go on
    bool attends(const InputEvent& e); // it was the last key of Ctrl+Alt+Del, and the system has been asked
    void sendPicture(Clock::time_point now);
    std::optional<DuePicture> takeDue(Clock::time_point now); // nothing: none is wanted yet
    bool usableOrKeyNext();                                   // when it isn't usable, the next picture is a key frame
    static void shrink(Frame* frame, double scale);
    void goOnWithTiles(); // the system's encoder gave up
    void sendPacket(const Packet& p, Clock::time_point captured);
    bool pictureDue(Clock::time_point now) const;

    bool linkFull() const { return m_link->queued() > 4 * Messages::kChunk; } // pictures wait here, not in the network

    void opened(); // on the link's thread
    void received(const std::string& message);
    void on(const Messages::Ready& m);
    void on(const InputEvent& e);
    void on(const Messages::Ack& m);
    void on(const Messages::NeedKey&);
    void on(const Messages::Select& m);
    void on(const Messages::Ping& m);
    void on(const Messages::PlayMacro& m);
    void on(const Messages::StopMacro&);
    void on(const Messages::Bye&);
    void on(const Messages::Moves& m);
    void on(const Messages::Pace& m);

    void on(const Messages::Hold& m) { m_holdWish = m.on; }

    template <class T>
    void on(const T&)
    {
        end("protocol");
    } // only a machine sends these

    // The pointer apart from the picture. The viewer draws it where its own hand is, so it is told of a place only when
    // that is another.
    void pointed(Pointer p);              // the desktop's thread
    void steered(double x, double y);     // the viewer put it there
    Clock::time_point pointerDue() const; // with m_lock held; max() = there is nothing to tell
    void sendPointer(Clock::time_point now);

    void offer(Frame f); // the capture's thread: the newest picture wins
    bool capture(int display);
    void send(const Wire::Any& m);
    void answer(const Wire::Any& m); // to something the viewer sent; left out when it does not take what it asks for
    bool usable();                   // the screen may be shown and controlled at this moment
    void signalMacro(const std::string& reason); // stops it without waiting
    void welcome();
    void stopMacro(const std::string& reason);

    Desktop& m_desktop;
    std::unique_ptr<Link> m_link;
    Options m_opt;
    Events m_events;
    Handshake::KeyPair m_keys;
    std::string m_transcript;
    std::string m_code;
    Identity m_identity;

    // the viewer did something; and wants the person's own input held
    std::atomic<bool> m_controls{ false };
    std::atomic<bool> m_holdWish{ true };
    LocalInput m_holds = LocalInput::Free; // the session's thread, as the next
    bool m_holding = false;

    std::mutex m_sendLock; // the channel's order is the network's order
    std::optional<Handshake::Keys> m_secure;

    std::mutex m_lock; // the rest, below
    std::condition_variable m_wake;
    State m_state = State::Idle;
    std::string m_reason;
    std::optional<Frame> m_slot;
    std::unique_ptr<Pacer> m_pacer;
    // in use; and which tiles this viewer takes
    Codec m_codec = Codec::Tiles;
    Codec m_tiles = Codec::Tiles;
    bool m_lighter = false;  // the viewer asked for it
    bool m_anyCodec = false; // whatever this computer offers
    bool m_needKey = true;
    int m_display = 0;
    int m_viewerFps = 60;
    std::optional<int> m_select;

    struct Pointing
    {
        // the desktop tells of it; and it has, since the viewer was told
        bool apart = false;
        bool moved = false;
        Pointer now;
        Pointer told;
        std::shared_ptr<const Pointer::Look> look; // not sent yet
        Clock::time_point next{};
        Clock::time_point steered{};
    } m_pointer;

    Trail m_trail; // the link's thread
    Clock::time_point m_began{};
    Clock::time_point m_joined{};
    Clock::time_point m_heard{};
    Clock::time_point m_checked{};
    Clock::time_point m_knownAt{};
    std::set<std::uint16_t> m_down; // the link's thread: which keys are held, for attends()
    bool m_released = false;        // because the viewer went quiet
    bool m_owesRelease = false;     // the session's thread: let go of everything once the desktop is back
    Summary m_summary;

    std::unique_ptr<Encoder> m_encoder; // the session's thread only
    ImagePtr m_last;                    // the picture sent last, for a key frame of an idle screen
    int m_touchUps = 0;
    std::uint32_t m_frame = 0;

    std::mutex m_macroLock;
    std::shared_ptr<MacroPlayer> m_player; // changed under m_macroLock and m_playerLock, so either is enough to read it
    std::mutex m_playerLock;               // held only for a moment: end() may come from the macro's own thread
    std::thread m_macroThread;
    std::atomic<bool> m_macroRunning{ false };
    std::atomic<bool> m_macroPaused{ false };
    std::atomic<bool> m_silent{ false };
    std::atomic<bool> m_toldViewOnly{ false };
    std::thread m_thread;
};

} // namespace updraft::desk
