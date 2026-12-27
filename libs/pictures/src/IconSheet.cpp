#include "updraft/pictures/IconSheet.h"

#include "IconBitmap.h"
#include "Reader.h"

#include <algorithm>
#include <cstdint>

namespace updraft::pictures
{

namespace
{

constexpr std::string_view kPng("\x89PNG\r\n\x1a\n", 8);
constexpr std::uint32_t kMostEntries = 256;

}

void IconSheet::keepLarger(std::optional<Picture> next, std::optional<Picture>* best)
{
    if (next && (!*best || next->width() > (*best)->width()))
    {
        *best = std::move(next);
    }
}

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

    Reader reader
    {
        bytes
    };

    std::uint64_t at = 8;
    for (std::uint32_t i = 0; i < kMostEntries && at + 8 <= bytes.size(); ++i)
    {
        const std::uint32_t size = reader.number(at + 4, 4, true);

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

    Reader reader
    {
        bytes
    };

    const std::uint32_t count = std::min(reader.u16(4), kMostEntries);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::uint32_t size = reader.u32(6 + std::uint64_t(i) * 16 + 8);
        const std::uint32_t at = reader.u32(6 + std::uint64_t(i) * 16 + 12);

        if (!reader.ok)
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
