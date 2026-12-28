#include "updraft/desk/RunTilesDecoder.h"

#include "TileReader.h"
#include "updraft/desk/Codecs.h"

namespace updraft::desk
{

void RunTilesDecoder::draw(Picture& to, const Rect& r, const std::uint32_t* from)
{
    for (int y = r.y; y < r.y + r.height; ++y)
    {
        std::uint8_t* out = to.data() + std::ptrdiff_t(y) * to.stride() + r.x * 4;
        for (int x = 0; x < r.width; ++x, out += 4, ++from)
        {
            out[0] = std::uint8_t(*from);
            out[1] = std::uint8_t(*from >> 8);
            out[2] = std::uint8_t(*from >> 16);
            out[3] = 0xFF;
        }
    }
}

RunTilesDecoder::RunTilesDecoder() = default;
RunTilesDecoder::~RunTilesDecoder() = default;

ImagePtr RunTilesDecoder::decode(const Packet& p, std::string* err)
{
    const auto refuse = [&](const char* why)
    {
        *err = why;

        return nullptr;
    };

    if (!Codecs::validSize(p.width, p.height))
    {
        return refuse("a picture of an impossible size");
    }

    const bool same = m_picture && m_picture->width() == p.width && m_picture->height() == p.height;

    if (!same && !p.key)
    {
        return refuse("a key picture is needed first");
    }

    if (p.data.empty())
    {
        return p.key ? refuse("an empty key picture") : ImagePtr(m_picture);
    }

    // once to see that all of it holds, and once to draw it
    std::uint32_t tiles = 0;
    TileReader check(p.data, p.width, p.height);

    for (; !check.atEnd(); ++tiles)
    {
        if (!check.next())
        {
            return refuse("a damaged picture");
        }
    }

    if (p.key && tiles != check.count())
    {
        return refuse("a damaged picture");
    }

    // the last picture may still be on screen: draw on a copy unless nobody else has it
    if (!same)
    {
        m_picture = std::make_shared<Picture>(p.width, p.height);
    }
    else if (m_picture.use_count() > 1)
    {
        m_picture = std::make_shared<Picture>(*m_picture);
    }

    for (TileReader in(p.data, p.width, p.height); !in.atEnd() && in.next();)
    {
        draw(*m_picture, in.place(), in.pixels());
    }

    return m_picture;
}

} // namespace updraft::desk
