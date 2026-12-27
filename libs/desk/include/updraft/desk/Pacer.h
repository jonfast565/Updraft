// +--------------------------------------------------------------------------------------------------+
// | File:        Pacer.h                                                                             |
// | Description: Decides when the next frame may be sent and how good it may be, from how soon the   |
// |              viewer acknowledges frames.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/AnnexB.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/Decoder.h"
#include "updraft/desk/Encoder.h"
#include "updraft/desk/EncodeSettings.h"
#include "updraft/desk/Frame.h"
#include "updraft/desk/Packet.h"

#include <cstddef>
#include <cstdint>
#include <deque>

namespace updraft::desk
{

// Decides when the next frame may be sent and how good it may be, from how soon the viewer acknowledges frames. When
// they come back late it steps down the bitrate, then the size, then the rate, and recovers slowly. Times are passed
// in, so it is tested without waiting.
class UPDRAFT_DESK_EXPORT Pacer
{
public:
    struct Quality
    {
        int bitrate = 0;
        double scale = 1; // of the display's size
        int fps = 60;
        bool operator==(const Quality&) const = default;
    };

    Pacer(int maxFps, bool hasBitrate)
        : m_maxFps(maxFps),
          m_first(hasBitrate ? 0 : kSizeStep),
          m_level(m_first)
    {}

    void limit(int fps) { m_maxFps = fps; } // from the next frame on

    bool maySend(Clock::time_point now) const { return now >= nextAt() && m_waiting.size() < window(); }

    Clock::time_point nextAt() const { return m_due; } // the frame rate alone

    void began(Clock::time_point now);                     // a frame was taken to be encoded: the rate counts from here
    void sent(std::uint32_t frame, Clock::time_point now); // and is on its way: the round trip counts from here
    void acknowledged(std::uint32_t frame, Clock::time_point now); // it, and every frame before it
    void check(Clock::time_point now);                             // a frame that is long overdue counts as slow too
    Quality quality() const;

    double roundTripMs() const { return m_smooth; }

    std::size_t waiting() const { return m_waiting.size(); }

    std::size_t window() const;

private:
    static constexpr int kSizeStep = 4;
    static constexpr int kLastStep = 8;
    void slower(Clock::time_point now);
    void measured(double ms, Clock::time_point now);

    struct Sent
    {
        std::uint32_t frame;
        Clock::time_point at;
    };

    int m_maxFps;
    int m_first;
    int m_level;
    std::deque<Sent> m_waiting;
    Clock::time_point m_due{};
    Clock::time_point m_changed{};
    Clock::time_point m_goodSince{};
    double m_smooth = 0;
    double m_best = 0;
};

} // namespace updraft::desk
