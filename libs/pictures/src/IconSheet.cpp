#include "updraft/pictures/IconSheet.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace updraft::pictures
{

namespace
{

constexpr std::string_view kPng("\x89PNG\r\n\x1a\n", 8);
constexpr std::uint32_t kMostEntries = 256;
constexpr int kMaxBitmap = 512;

// Numbers of a file nobody checked; `ok` turns false for good when one lies past its end.
struct Reader
{
    std::string_view data;
    bool ok = true;

    std::uint32_t number(std::uint64_t at, unsigned size, bool big)
    {
        if (at > data.size() || data.size() - at < size)
        {
            ok = false;
            return 0;
        }

        std::uint32_t n = 0;

        for (unsigned i = 0; i < size; ++i)
        {
            n = n << 8 | static_cast<unsigned char>(data[std::size_t(at) + (big ? i : size - 1 - i)]);
        }

        return n;
    }

    std::uint32_t u8(std::uint64_t at) { return number(at, 1, false); }

    std::uint32_t u16(std::uint64_t at) { return number(at, 2, false); }

    std::uint32_t u32(std::uint64_t at) { return number(at, 4, false); }
};

void keepLarger(std::optional<Picture> next, std::optional<Picture>* best)
{
    if (next && (!*best || next->width() > (*best)->width()))
    {
        *best = std::move(next);
    }
}

// A bitmap as icons hold it: upside down, twice as high as it is, because a mask of one bit per pixel follows.
class IconBitmap
{
public:
    static std::optional<Picture> read(std::string_view bytes)
    {
        IconBitmap b
        {
            {
                bytes
            }
        };

        Reader& r = b.m_r;
        const std::uint32_t head = r.u32(0), wide = r.u32(4), high = r.u32(8) / 2;
        b.m_bits = r.u16(14);

        const bool plain = r.u32(16) == 0;
        if (!r.ok || head < 40 || head > 200 || !plain || wide == 0 || high == 0 || wide > std::uint32_t(kMaxBitmap) ||
            high > std::uint32_t(kMaxBitmap))
        {
            return std::nullopt;
        }

        const std::uint32_t used = r.u32(32), colours = b.m_bits > 8 ? 0 : used == 0 ? 1u << b.m_bits : used;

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

private:
    explicit IconBitmap(Reader r)
        : m_r(r)
    {}

    std::optional<Picture> picture(int wide, int high)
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

    std::array<std::uint8_t, 4> pixel(std::uint64_t row, std::uint64_t x) // blue, green, red, opacity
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

        const std::uint32_t bits = m_r.u8(line + x * m_bits / 8),
                            index = bits >> (8 - m_bits - x * m_bits % 8) & ((1u << m_bits) - 1);

        if (index >= m_colours)
        {
            return {};
        }

        return from(m_palette + std::uint64_t(index) * 4, false);
    }

    // Icons without one are whole.
    bool masked(std::uint64_t row, std::uint64_t x) const
    {
        Reader r
        {
            m_r.data
        };

        const std::uint32_t bits = r.u8(m_mask + row * m_maskStride + x / 8);
        return r.ok && (bits >> (7 - x % 8) & 1) != 0;
    }

    Reader m_r;
    std::uint32_t m_bits = 0, m_colours = 0;
    std::uint64_t m_palette = 0, m_rows = 0, m_stride = 0, m_mask = 0, m_maskStride = 0;
};

} // namespace

std::optional<Picture> IconSheet::windowsEntry(std::string_view bytes)
{
    return bytes.starts_with(kPng) ? Picture::fromPng(bytes, nullptr) : IconBitmap::read(bytes);
}

std::optional<Picture> IconSheet::largest(std::string_view bytes, std::string* why)
{
    auto found = bytes.starts_with("icns")                            ? mac(bytes)
                 : bytes.starts_with(std::string_view("\0\0\1\0", 4)) ? windows(bytes)
                                                                      : std::nullopt;

    if (!found && why)
    {
        *why = "there is no picture in it that can be read";
    }

    return found;
}

// "icns", its length, then entries: a name of four letters, the length with these eight bytes, the picture.
std::optional<Picture> IconSheet::mac(std::string_view bytes)
{
    std::optional<Picture> best;

    Reader r
    {
        bytes
    };

    std::uint64_t at = 8;
    for (std::uint32_t i = 0; i < kMostEntries && at + 8 <= bytes.size(); ++i)
    {
        const std::uint32_t size = r.number(at + 4, 4, true);

        if (size < 8 || size > bytes.size() - at)
        {
            break;
        }

        const std::string_view one = bytes.substr(std::size_t(at) + 8, size - 8);
        if (one.starts_with(kPng))
        {
            keepLarger(Picture::fromPng(one, nullptr), &best);
        }

        at += size;
    }

    return best;
}

std::optional<Picture> IconSheet::windows(std::string_view bytes)
{
    std::optional<Picture> best;

    Reader r
    {
        bytes
    };

    const std::uint32_t count = std::min(r.u16(4), kMostEntries);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::uint32_t size = r.u32(6 + std::uint64_t(i) * 16 + 8), at = r.u32(6 + std::uint64_t(i) * 16 + 12);

        if (!r.ok)
        {
            break;
        }

        if (at < bytes.size())
        {
            keepLarger(windowsEntry(bytes.substr(at, size)), &best);
        }
    }

    return best;
}

} // namespace updraft::pictures
