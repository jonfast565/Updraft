#include "IconBitmap.h"

#include "Reader.h"
#include "updraft/pictures/Picture.h"

#include <array>
#include <cstdint>

namespace updraft::pictures
{

std::optional<Picture> IconBitmap::read(std::string_view bytes)
{
    IconBitmap b
    {
        {
            bytes
        }
    };

    Reader& r = b.m_r;
    const std::uint32_t head = r.u32(0);
    const std::uint32_t wide = r.u32(4);
    const std::uint32_t high = r.u32(8) / 2;
    b.m_bits = r.u16(14);

    const bool plain = r.u32(16) == 0;
    if (!r.ok || head < 40 || head > 200 || !plain || wide == 0 || high == 0 || wide > std::uint32_t(kMaxBitmap) ||
        high > std::uint32_t(kMaxBitmap))
    {
        return std::nullopt;
    }

    const std::uint32_t used = r.u32(32);
    const std::uint32_t colours = b.m_bits > 8 ? 0 : used == 0 ? 1u << b.m_bits : used;

    if ((b.m_bits != 1 && b.m_bits != 4 && b.m_bits != 8 && b.m_bits != 24 && b.m_bits != 32) || colours > 256)
    {
        return std::nullopt;
    }

    b.m_palette = head;
    b.m_colours = colours;
    b.m_rows = std::uint64_t(head) + colours * 4;
    b.m_stride = (std::uint64_t(wide) * b.m_bits + 31) / 32 * 4;
    b.m_mask = b.m_rows + b.m_stride * high;
    b.m_maskStride = (std::uint64_t(wide) + 31) / 32 * 4;
    return b.picture(int(wide), int(high));
}

std::optional<Picture> IconBitmap::picture(int wide, int high)
{
    Picture out(wide, high);
    bool opaque = false; // older ones of 32 bits leave the fourth byte at zero and mean the mask

    for (int y = 0; y < high; ++y)
    {
        for (int x = 0; x < wide; ++x)
        {
            const auto c = pixel(std::uint64_t(high - 1 - y), std::uint64_t(x));

            if (!m_r.ok)
            {
                return std::nullopt;
            }

            opaque = opaque || c[3] != 0;
            out.set(x, y, c[2], c[1], c[0], c[3]);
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
    Reader r
    {
        m_r.data
    };

    const std::uint32_t bits = r.u8(m_mask + row * m_maskStride + x / 8);
    return r.ok && (bits >> (7 - x % 8) & 1) != 0;
}

} // namespace updraft::pictures
