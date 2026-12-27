// +--------------------------------------------------------------------------------------------------+
// | File:        Pixels.h                                                                            |
// | Description: Pixel work the platform backends share, kept here so it is tested on every          |
// |              platform.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Image.h"
#include "updraft/desk/Picture.h"
#include "updraft/desk/PointerShape.h"
#include "updraft/desk/Rect.h"

#include <cstdint>
#include <memory>

namespace updraft::desk
{

// Pixel work the platform backends share, kept here so it is tested on every platform.
class UPDRAFT_DESK_EXPORT Pixels
{
public:
    static void drawPointer(Picture* onto, const PointerShape& pointer, int x, int y);
    // BGRA <-> NV12 (BT.709, limited range), what video codecs take. The size must be even.
    static void toNv12(const Image& from, std::uint8_t* y, std::uint8_t* uv, int stride);
    static std::shared_ptr<Picture> fromNv12(const std::uint8_t* y, const std::uint8_t* uv, int stride, int width,
                                             int height);
    // Copies `r` between pictures of one size.
    static void copy(const std::uint8_t* from, int fromStride, Picture* to, const Rect& r);

private:
    static std::uint8_t byte(int v);
    // The pointer's colour, already multiplied, over what is there.
    static void drawPixel(std::uint8_t* pixel, std::uint32_t argb, bool inverts);
};

} // namespace updraft::desk
