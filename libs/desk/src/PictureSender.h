// +--------------------------------------------------------------------------------------------------+
// | File:        PictureSender.h                                                                     |
// | Description: The pictures of a session: the newest one waits here until the viewer can take it,  |
// |              is encoded and sent in pieces.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PictureHost.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Encoder.h"
#include "updraft/desk/Frame.h"
#include "updraft/desk/Pacer.h"
#include "updraft/desk/Packet.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>

namespace updraft::desk
{

// The pictures of a session: the newest one waits here until the viewer can take it, is encoded and sent in pieces.
// What says so needs the session's lock; the rest is the session's thread's.
class PictureSender
{
public:
    PictureSender(PictureHost& host, std::mutex& lock)
        : m_host(host),
          m_lock(lock)
    {}

    PictureSender(const PictureSender&) = delete;
    PictureSender& operator=(const PictureSender&) = delete;

    // With the lock held.
    void agree(Codec codec, Codec tiles, int fps); // what the viewer takes: in use, and which tiles

    int fps() const { return m_fps; }

    void limit(int fps);
    void begin();        // another display is shown
    void offer(Frame f); // the newest picture wins
    void acknowledged(std::uint32_t frame, Clock::time_point now);
    void check(Clock::time_point now);

    void needKey() { m_needKey = true; }

    void drop() { m_slot.reset(); }

    bool due(Clock::time_point now) const;
    Clock::time_point wakeAt(Clock::time_point now) const; // max() = nothing waits

    // On the session's thread, without the lock.
    bool makeEncoder();
    void send(Clock::time_point now);

    std::uint32_t sent() const { return m_frame; }

private:
    // A picture whose turn it is, and how it is to be sent.
    struct DuePicture
    {
        Frame frame;
        Pacer::Quality quality;
        bool key = false;
    };

    std::optional<DuePicture> takeDue(Clock::time_point now); // nothing: none is wanted yet
    bool usableOrKeyNext();                                   // when it isn't usable, the next picture is a key frame
    static void shrink(Frame* frame, double scale);
    void goOnWithTiles(); // the system's encoder gave up
    void sendPacket(const Packet& p, Clock::time_point captured);

    PictureHost& m_host;
    std::mutex& m_lock; // the session's, for these
    std::optional<Frame> m_slot;
    std::unique_ptr<Pacer> m_pacer;
    Codec m_codec = Codec::Tiles;
    Codec m_tiles = Codec::Tiles;
    int m_fps = 60; // the viewer's
    bool m_needKey = true;

    std::unique_ptr<Encoder> m_encoder; // the session's thread only, as the next
    ImagePtr m_last;                    // the picture sent last, for a key frame of an idle screen
    int m_touchUps = 0;
    std::uint32_t m_frame = 0;
};

} // namespace updraft::desk
