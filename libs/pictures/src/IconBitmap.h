// +--------------------------------------------------------------------------------------------------+
// | File:        IconBitmap.h                                                                        |
// | Description: A bitmap as icons hold it: upside down, twice as high as it is, because a mask of   |
// |              one bit per pixel follows.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Reader.h"
#include "updraft/pictures/Picture.h"

#include <array>
#include <cstdint>

namespace updraft::pictures
{

// A bitmap as icons hold it: upside down, twice as high as it is, because a mask of one bit per pixel follows.
class IconBitmap
{
    static constexpr int kMaxBitmap = 512;

public:
    static std::optional<Picture> read(std::string_view bytes);

private:
    explicit IconBitmap(Reader r)
        : m_r(r)
    {}

    std::optional<Picture> picture(int wide, int high);
    bool readRow(int y, Picture* out, bool* opaque); // `opaque` becomes true when a pixel of it isn't clear

    std::array<std::uint8_t, 4> pixel(std::uint64_t row, std::uint64_t x); // blue, green, red, opacity

    // Icons without one are whole.
    bool masked(std::uint64_t row, std::uint64_t x) const;

    Reader m_r;
    std::uint32_t m_bits = 0;
    std::uint32_t m_colours = 0;
    std::uint64_t m_palette = 0;
    std::uint64_t m_rows = 0;
    std::uint64_t m_stride = 0;
    std::uint64_t m_mask = 0;
    std::uint64_t m_maskStride = 0;
};

} // namespace updraft::pictures
