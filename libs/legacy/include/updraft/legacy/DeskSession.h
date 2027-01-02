// +--------------------------------------------------------------------------------------------------+
// | File:        DeskSession.h                                                                       |
// | Description: The machine's side of one session, as desk::HostSession is it for the agent: the    |
// |              same messages, limits and ends, but in one thread and with time passed in           |
// |              (milliseconds of Screen::milliseconds).                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/HeldInput.h"
#include "updraft/desk/Messages.h"
#include "updraft/desk/Wire.h"
#include "updraft/fleet/DeskEnding.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Screen.h"
#include "updraft/legacy/ScreenTiles.h"
#include "updraft/sealed/SecureChannel.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <string>

namespace updraft::legacy
{

// The machine's side of one session, as desk::HostSession is it for the agent: the same messages, limits and ends, but
// in one thread and with time passed in (milliseconds of Screen::milliseconds). It does nothing by itself.
class UPDRAFT_LEGACY_EXPORT DeskSession
{
public:
    struct Options
    {
        bool control = false;      // it may be taken, at any time
        std::string whyNotControl; // else
        int maxFps = 60;
        std::uint64_t longest = 60 * 60 * 1000;
        std::uint64_t joinWithin = 2 * 60 * 1000;
        std::uint64_t quietRelease = 4000;
        std::uint64_t quietEnd = 12000;
    };

    struct Line
    {
        std::function<void(std::string record)> send;
        std::function<std::size_t()> waiting; // bytes the other side did not take yet
    };

    DeskSession(Screen& screen, const Options& options, sealed::SecureChannel channel, std::uint64_t now, Line line)
        : m_screen(screen),
          m_opt(options),
          m_channel(std::move(channel)),
          m_tiles(screen),
          m_line(std::move(line)),
          m_began(now)
    {}

    ~DeskSession() { release(); }

    DeskSession(const DeskSession&) = delete;
    DeskSession& operator=(const DeskSession&) = delete;

    void received(const std::string& record, std::uint64_t now);
    void tick(std::uint64_t now); // the limits, the screen's state and the person's End; also while a request waits
    // Sends what changed, if the viewer has taken what was sent before. `reading`: milliseconds for looking at the
    // screen. `most`: bytes, about.
    void draw(std::uint64_t now, int reading = kReading, std::size_t most = kPacket);
    void end(const std::string& reason); // the first reason stands; everything held is let go at once
    void finish(std::uint64_t now);      // tells the viewer why

    // How long the relay may keep a request, in milliseconds: nobody looks at the screen meanwhile. Short while
    // something moves there or the viewer does something, else as long as a beginning may go unseen.
    int pause(std::uint64_t now) const;

    static constexpr int kReading = 120;              // then input has its turn
    static constexpr std::size_t kPacket = 96 * 1024; // of a picture: more goes with the next

    bool over() const { return !m_reason.empty(); }

    bool live() const { return m_live; }

    const std::string& reason() const { return m_reason; }

    std::uint64_t left(std::uint64_t now) const; // milliseconds
    fleet::DeskEnding::Counts counts(std::uint64_t now) const;

    bool controls() const { return m_controls; } // the viewer has taken control

private:
    using M = desk::Messages;
    static constexpr std::size_t kFrames = 3;    // on their way
    static constexpr std::uint64_t kBusy = 3000; // milliseconds after the last change or input
    static constexpr int kQuietPause = 150;
    void on(const M::Ready& m);
    void on(const M::Control& m);
    void on(const M::SoundWish& m);
    void on(const desk::InputEvent& e);
    void on(const M::Ack& m);

    void on(const M::NeedKey&) { m_key = true; }

    void on(const M::Select& m)
    {
        if (m.display == 0)
        {
            m_welcome = true;
        }
    }

    void on(const M::Ping& m)
    {
        if (m_line.waiting() < kPacket)
        {
            send(M::Pong
            {
                m.stamp
            });
        }
    } // who asks without reading gets no answer

    void on(const M::PlayMacro&) { notice("macros-off"); }

    void on(const M::StopMacro&) {}

    void on(const M::Hold&) { cannotHold(); }

    void on(const M::Bye&) { end("ended-by-viewer"); }

    template <class Other>
    void on(const Other&)
    {
        end("protocol");
    } // what only a machine says

    void send(const desk::Wire::Any& m) { m_line.send(m_channel.seal(desk::Wire::encode(m))); }

    bool look();                   // false: it is over, the screen can't be shown now
    void cannotHold();             // the person's own input
    void notice(const char* code); // once
    void welcome(std::uint64_t now);
    void picture(std::string data, bool key, std::uint64_t now);
    void release();
    std::uint64_t controlled(std::uint64_t now) const; // milliseconds in all

    Screen& m_screen;
    Options m_opt;
    sealed::SecureChannel m_channel;
    ScreenTiles m_tiles;
    Line m_line;
    desk::HeldInput m_held;
    std::string m_reason;
    std::vector<std::string> m_told;
    std::uint64_t m_began;
    std::uint64_t m_joined = 0;
    std::uint64_t m_heard = 0;
    std::uint64_t m_checked = 0;
    std::uint64_t m_moved = 0;
    std::uint64_t m_due = 0;
    std::uint64_t m_ended = 0;
    std::deque<std::uint32_t> m_onTheWay;
    std::uint32_t m_frame = 0;
    int m_fps = 1;
    bool m_controls = false;
    std::uint64_t m_since = 0;      // it was taken
    std::uint64_t m_controlled = 0; // milliseconds, the times before
    bool m_saidCannot = false;
    bool m_live = false;
    bool m_key = true;
    bool m_welcome = true;
    std::int64_t m_keys = 0;
    std::int64_t m_clicks = 0;
    std::int64_t m_characters = 0;
};

} // namespace updraft::legacy
