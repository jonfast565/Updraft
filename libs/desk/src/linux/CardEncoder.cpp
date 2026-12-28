#include "CardEncoder.h"

#include "Stream.h"
#include "updraft/desk/AnnexB.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Codecs.h"

#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_enc_h264.h>
#include <algorithm>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

namespace updraft::desk
{

std::optional<Packet> CardEncoder::encode(const Frame& f, bool key, std::string* err)
{
    const int w = f.image->width() & ~1;
    const int h = f.image->height() & ~1;

    if (!Codecs::validSize(w, h) || !f.image->pixels())
    {
        *err = "the picture cannot be encoded";

        return std::nullopt;
    }

    if (!m_stream || !m_stream->is(w, h))
    {
        m_stream = std::make_unique<Stream>(*m_card, w, h);

        if (!m_stream->begin())
        {
            m_stream.reset();

            *err = "the graphics card has no H.264 encoder for this size";

            return std::nullopt;
        }

        key = true;
    }

    Packet packet
    {
        Codec::H264,
        key,
        w,
        h,
        {}
    };

    if (!m_stream->encode(*f.image, key, m_settings, &packet.data))
    {
        m_stream.reset();

        *err = "the graphics card could not encode";

        return std::nullopt;
    }

    const auto units = AnnexB::units(packet.data);

    const auto matches = [](std::string_view u)
    {
        return AnnexB::type(u) == 7;
    };

    if (key && std::none_of(units.begin(), units.end(), matches))
    {
        packet.data.insert(0, m_stream->sets());
    }

    return packet;
}

} // namespace updraft::desk
