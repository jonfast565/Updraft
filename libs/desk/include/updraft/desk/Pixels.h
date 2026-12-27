#pragma once
#include "updraft/desk/Types.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace updraft::desk
{

// A mouse pointer's picture, where the system hands it over apart from the screen.
struct PointerShape
{
    int width = 0, height = 0;
    std::vector<std::uint32_t> argb;  // premultiplied
    std::vector<std::uint8_t> invert; // 1 = invert what is behind this pixel (Windows' text cursor); empty = none
};

// Pixel work the platform backends share, kept here so it is tested on every platform.
class UPDRAFT_DESK_EXPORT Pixels
{
public:
    static void drawPointer(Picture* onto, const PointerShape& p, int x, int y);
    // BGRA <-> NV12 (BT.709, limited range), what video codecs take. The size must be even.
    static void toNv12(const Image& from, std::uint8_t* y, std::uint8_t* uv, int stride);
    static std::shared_ptr<Picture> fromNv12(const std::uint8_t* y, const std::uint8_t* uv, int stride, int width,
                                             int height);
    // Copies `r` between pictures of one size.
    static void copy(const std::uint8_t* from, int fromStride, Picture* to, const Rect& r);
};

} // namespace updraft::desk
