// +--------------------------------------------------------------------------------------------------+
// | File:        HostSession.h                                                                       |
// | Description: The machine's side of one session: it proves which machine it is, shows the screen  |
// |              to the holder of the grant's key, and lets input through only while the viewer has  |
// |              taken control, which the grant, the owner and the person there must all allow.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/desk/Channel.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/Link.h"
#include "updraft/desk/MacroPlayer.h"
#include "updraft/desk/Messages.h"
#include "updraft/desk/Trail.h"
#include "updraft/desk/Wire.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace updraft::sound
{

class SoundDevices;

}

namespace updraft::desk
{

class ControlTurn;
class HostSound;
class ScreenWatch;
class PictureSender;
class PointerFeed;
class SessionMacro;

// The machine's side of one session: it proves which machine it is, shows the screen to the holder of the grant's key,
// and lets input through only while the viewer has taken control, which the grant, the owner and the person there
// must all allow. Whatever ends it, held keys and buttons
// are released first. Everything runs on its own threads; events come on them too.
class UPDRAFT_DESK_EXPORT HostSession
{
public:
    struct Options
    {
        std::string session;
        std::string viewerKey;
        std::string machineId;
        Scope scope = Scope::View; // Control: the viewer may take it, at any time; all who have a say agreed
        std::string whyNotControl = "view-only"; // else what the viewer is told
        bool macros = false;                     // the owner allows macros (they also need Control)
        int maxFps = 60;
        bool hold =
            // while the viewer has control, the person's own mouse and keyboard do nothing (Desktop::holdLocal)
            false;
        bool unattended = false; // goes on at the sign-in screen, a locked screen and the system's own prompts
        std::function<void()>
            attention; // Ctrl+Alt+Del, where only the system itself can press it; empty: keys like any others
        std::string whyNotSound = "sound-off";    // the machine's sound and the viewer's voice; "" = the viewer may
        std::string whyNotMicrophone = "mic-off"; // "" = the person there is asked each time
        std::function<std::shared_ptr<sound::SoundDevices>()> sound; // empty: this computer's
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
        int controlled = 0;                   // seconds of it that the viewer had control
        std::array<int, kSoundLines> sound{}; // seconds of it that each line was on
        std::uint32_t frames = 0;
    };

    struct Events
    {
        std::function<void()> live;                              // the viewer proved it holds the key
        std::function<void(const MacroPlayer::Progress&)> macro; // a macro the viewer plays in the session
        std::function<void(LocalInput)> held;                    // the person's own mouse and keyboard, at each change
        std::function<void(bool)> controlled;                    // the viewer took control, or gave it back
        std::function<void(bool asking)> microphone;             // ask the person, or close the question
        std::function<void(SoundLine, bool on)> sounds;          // at each change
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
    void answerMicrophone(bool yes);     // the person's answer to Events::microphone
    void endMicrophone();                // they turned it off

private:
    class Showing;

    enum class State
    {
        Idle,
        Opening,
        Waiting,
        Live,
        Ending
    };

    void run(); // the session's thread: getting ready, pictures, limits
    bool prepare();
    void loop();
    void finish();
    bool tick(Clock::time_point now); // the limits; false when the session is over

    std::size_t piece() const; // of a picture: smaller while there is sound

    bool linkFull() const { return m_link->queued() > 4 * piece(); } // pictures wait here, not in the network

    bool waitForRoom(); // between pieces; false when the session is over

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
    void on(const Messages::Hold& m);
    void on(const Messages::Control& m);
    void on(const Messages::SoundWish& m);
    void on(const Messages::Sound& m);

    template <class T>
    void on(const T&)
    {
        end("protocol");
    } // only a machine sends these

    // The pointer apart from the picture. The viewer draws it where its own hand is, so it is told of a place only when
    // that is another.
    void pointed(Pointer p);              // the desktop's thread
    Clock::time_point pointerDue() const; // with m_lock held; max() = there is nothing to tell
    void sendPointer(Clock::time_point now);

    void offer(Frame f); // the capture's thread
    bool capture(int display);
    void send(const Wire::Any& m);
    void answer(const Wire::Any& m); // to something the viewer sent; left out when it does not take what it asks for
    bool usable();                   // the screen may be shown and controlled at this moment
    void welcome();
    void makeMacro();
    void makeSound();
    void tellMacro(const MacroPlayer::Progress& p);

    Desktop& m_desktop;
    std::unique_ptr<Link> m_link;
    Options m_opt;
    Events m_events;
    Handshake::KeyPair m_keys;
    std::string m_transcript;
    std::string m_code;
    Identity m_identity;

    std::mutex m_sendLock; // the channel's order is the network's order
    std::optional<Handshake::Keys> m_secure;

    std::mutex m_lock; // the rest, below
    std::condition_variable m_wake;
    State m_state = State::Idle;
    std::string m_reason;
    bool m_lighter = false;  // the viewer asked for it
    bool m_anyCodec = false; // whatever this computer offers
    int m_display = 0;
    std::optional<int> m_select;

    Trail m_trail; // the link's thread
    Clock::time_point m_began{};
    Clock::time_point m_joined{};
    Clock::time_point m_heard{};
    Clock::time_point m_checked{};
    bool m_released = false; // because the viewer went quiet
    Summary m_summary;

    std::unique_ptr<Showing> m_showing;
    std::unique_ptr<PictureSender> m_pictures;
    std::unique_ptr<PointerFeed> m_pointer; // its calls need m_lock
    std::unique_ptr<ControlTurn> m_turn;
    std::unique_ptr<ScreenWatch> m_screen; // the session's thread
    std::unique_ptr<SessionMacro> m_macro;
    std::unique_ptr<HostSound> m_sound;
    std::atomic<bool> m_silent{ false };
    base::ThreadHandle m_thread;
};

} // namespace updraft::desk
