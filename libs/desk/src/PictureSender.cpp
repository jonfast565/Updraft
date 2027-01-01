#include "PictureSender.h"

#include "updraft/desk/Codecs.h"
#include "updraft/desk/Messages.h"
#include "updraft/desk/Picture.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace updraft::desk
{

namespace
{

using std::chrono::milliseconds;
using M = Messages;

}

void PictureSender::agree(Codec codec, Codec tiles, int fps)
{
    m_codec = codec;
    m_tiles = tiles;
    m_fps = fps;
}

void PictureSender::limit(int fps)
{
    m_fps = fps;

    if (m_pacer)
    {
        m_pacer->limit(fps);
    }
}

void PictureSender::begin()
{
    m_slot.reset();
    m_needKey = true;
    m_pacer = std::make_unique<Pacer>(m_fps, m_codec == Codec::H264);
}

// An unsent picture is replaced, and what changed in it is added to what changed since.
void PictureSender::offer(Frame f)
{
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

void PictureSender::acknowledged(std::uint32_t frame, Clock::time_point now)
{
    if (m_pacer)
    {
        m_pacer->acknowledged(frame, now);
    }
}

void PictureSender::check(Clock::time_point now)
{
    if (m_pacer)
    {
        m_pacer->check(now);
    }
}

bool PictureSender::due(Clock::time_point now) const
{
    return m_host.live() && m_slot && m_pacer && m_pacer->maySend(now) && !m_host.linkFull();
}

Clock::time_point PictureSender::wakeAt(Clock::time_point now) const
{
    auto at = Clock::time_point::max();

    if (m_slot && m_pacer && m_pacer->nextAt() > now)
    {
        at = m_pacer->nextAt();
    }

    if (m_slot && m_host.linkFull())
    {
        at = std::min<Clock::time_point>(at, now + milliseconds(5)); // nothing tells us when it drains
    }

    return at;
}

bool PictureSender::makeEncoder()
{
    m_last.reset();
    m_encoder = Codecs::encoder(m_codec);

    return m_encoder != nullptr;
}

void PictureSender::send(Clock::time_point now)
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
        return m_host.end("capture");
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
        return m_host.end("capture");
    }

    goOnWithTiles();
}

std::optional<PictureSender::DuePicture> PictureSender::takeDue(Clock::time_point now)
{
    const std::lock_guard lock(m_lock);

    if (!m_host.live() || !m_pacer || !m_pacer->maySend(now) || m_host.linkFull())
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

bool PictureSender::usableOrKeyNext()
{
    if (m_host.usable())
    {
        return true;
    }

    const std::lock_guard lock(m_lock);

    m_needKey = true;
    return false;
}

void PictureSender::shrink(Frame* frame, double scale)
{
    const int width = std::max(2, int(frame->image->width() * scale) & ~1);
    const int height = std::max(2, int(frame->image->height() * scale) & ~1);

    frame->image = Picture::scaled(*frame->image, width, height);
    frame->dirty.clear();
}

void PictureSender::goOnWithTiles()
{
    const std::lock_guard lock(m_lock);

    m_codec = m_tiles;
    m_encoder = Codecs::encoder(m_tiles);
    m_pacer = std::make_unique<Pacer>(m_fps, false);
    m_needKey = true;
}

void PictureSender::sendPacket(const Packet& p, Clock::time_point captured)
{
    if (p.data.size() > M::kMaxVideo)
    {
        return m_host.end("capture");
    }

    const std::uint32_t frame = ++m_frame;

    {
        const std::lock_guard lock(m_lock);

        m_pacer->sent(frame, Clock::now());
    }

    const auto stamp =
        std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(captured.time_since_epoch()).count());
    for (std::size_t at = 0; at < p.data.size();)
    {
        if (at > 0 && !m_host.waitForRoom())
        {
            return;
        }

        const std::string_view piece = std::string_view(p.data).substr(at, m_host.piece());

        m_host.send(M::Video
        {
            frame,
            p.codec,
            p.key,
            p.width,
            p.height,
            stamp,
            std::uint32_t(p.data.size()),
            std::uint32_t(at),
            piece
        });
        at += piece.size();
    }
}

} // namespace updraft::desk
