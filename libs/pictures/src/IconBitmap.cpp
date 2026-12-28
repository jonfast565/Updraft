#include "IconBitmap.h"

#include "Reader.h"
#include "updraft/pictures/Picture.h"

#include <array>
#include <cstdint>

namespace updraft::pictures
{

std::optional<Picture> IconBitmap::read(std::string_view bytes)
{
    IconBitmap bitmap
    {
        {
            bytes
        }
    };

    Reader& reader = bitmap.m_r;
    const std::uint32_t head = reader.u32(0);
    const std::uint32_t wide = reader.u32(4);
    const std::uint32_t high = reader.u32(8) / 2;

    bitmap.m_bits = reader.u16(14);

    const bool plain = reader.u32(16) == 0;
    if (!reader.ok || head < 40 || head > 200 || !plain || wide == 0 || high == 0 || wide > std::uint32_t(kMaxBitmap) ||
        high > std::uint32_t(kMaxBitmap))
    {
        return std::nullopt;
    }

    const std::uint32_t used = reader.u32(32);
    const std::uint32_t colours = bitmap.m_bits > 8 ? 0 : used == 0 ? 1u << bitmap.m_bits : used;

    if ((bitmap.m_bits != 1 && bitmap.m_bits != 4 && bitmap.m_bits != 8 && bitmap.m_bits != 24 &&
         bitmap.m_bits != 32) ||
        colours > 256)
    {
        return std::nullopt;
    }

    bitmap.m_palette = head;
    bitmap.m_colours = colours;
    bitmap.m_rows = std::uint64_t(head) + colours * 4;
    bitmap.m_stride = (std::uint64_t(wide) * bitmap.m_bits + 31) / 32 * 4;
    bitmap.m_mask = bitmap.m_rows + bitmap.m_stride * high;
    bitmap.m_maskStride = (std::uint64_t(wide) + 31) / 32 * 4;
    return bitmap.picture(int(wide), int(high));
}

std::optional<Picture> IconBitmap::picture(int wide, int high)
{
    Picture out(wide, high);
    bool opaque = false; // older ones of 32 bits leave the fourth byte at zero and mean the mask

    for (int y = 0; y < high; ++y)
    {
        if (!readRow(y, &out, &opaque))
        {
            return std::nullopt;
        }
    }

    if (m_bits == 32 && opaque)
    {
        return out;
    }

    for (int y = 0; y < high; ++y)
    {
        for (int x = 0; x < wide; ++x)
        {
            out.set(x, y, out.at(x, y, 0), out.at(x, y, 1), out.at(x, y, 2),
                    masked(std::uint64_t(high - 1 - y), std::uint64_t(x)) ? 0 : 255);
        }
    }

    return out;
}

bool IconBitmap::readRow(int y, Picture* out, bool* opaque)
{
    for (int x = 0; x < out->width(); ++x)
    {
        const auto colours = pixel(std::uint64_t(out->height() - 1 - y), std::uint64_t(x));

        if (!m_r.ok)
        {
            return false;
        }

        *opaque = *opaque || colours[3] != 0;

        out->set(x, y, colours[2], colours[1], colours[0], colours[3]);
    }

    return true;
}

std::array<std::uint8_t, 4> IconBitmap::pixel(std::uint64_t row, std::uint64_t x)
{
    const std::uint64_t line = m_rows + row * m_stride;

    const auto from = [this](std::uint64_t at, bool four)
    {
        return std::array<std::uint8_t, 4>
        {
            std::uint8_t(m_r.u8(at)), std::uint8_t(m_r.u8(at + 1)), std::uint8_t(m_r.u8(at + 2)),
            std::uint8_t(four ? m_r.u8(at + 3) : 0)
        };
    };

    if (m_bits >= 24)
    {
        return from(line + x * m_bits / 8, m_bits == 32);
    }

    const std::uint32_t bits = m_r.u8(line + x * m_bits / 8);
    const std::uint32_t index = bits >> (8 - m_bits - x * m_bits % 8) & ((1u << m_bits) - 1);

    if (index >= m_colours)
    {
        return {};
    }

    return from(m_palette + std::uint64_t(index) * 4, false);
}

bool IconBitmap::masked(std::uint64_t row, std::uint64_t x) const
{
    Reader reader
    {
        m_r.data
    };

    const std::uint32_t bits = reader.u8(m_mask + row * m_maskStride + x / 8);

    return reader.ok && (bits >> (7 - x % 8) & 1) != 0;
}

} // namespace updraft::pictures
