#include "updraft/desk/Pixels.h"

#include "updraft/desk/PointerShape.h"

#include <algorithm>
#include <cstring>

namespace updraft::desk
{

void Pixels::drawPointer(Picture* onto, const PointerShape& pointer, int x, int y)
{
    if (pointer.argb.size() < std::size_t(pointer.width) * std::size_t(pointer.height))
    {
        return;
    }

    const Rect rect = Rect{ x, y, pointer.width, pointer.height }.clipped(onto->width(), onto->height());
    for (int py = rect.y; py < rect.y + rect.height; ++py)
    {
        std::uint8_t* to = onto->data() + std::ptrdiff_t(py) * onto->stride() + rect.x * 4;
        for (int px = rect.x; px < rect.x + rect.width; ++px, to += 4)
        {
            const std::size_t i = std::size_t(py - y) * std::size_t(pointer.width) + std::size_t(px - x);
            const bool inverts = !pointer.invert.empty() && pointer.invert[i];

            drawPixel(to, pointer.argb[i], inverts);
        }
    }
}

void Pixels::drawPixel(std::uint8_t* pixel, std::uint32_t argb, bool inverts)
{
    if (inverts)
    {
        for (int k = 0; k < 3; ++k)
        {
            pixel[k] = std::uint8_t(255 - pixel[k]);
        }

        return;
    }

    const std::uint32_t keep = 255 - (argb >> 24);
    for (int k = 0; k < 3; ++k)
    {
        pixel[k] = std::uint8_t(std::min<std::uint32_t>(255, ((argb >> (8 * k)) & 255) + pixel[k] * keep / 255));
    }
}

std::uint8_t Pixels::byte(int v)
{
    return std::uint8_t(std::clamp(v, 0, 255));
}

// Fixed point, 1/65536. Colour is averaged over each 2x2 block.
void Pixels::toNv12(const Image& from, std::uint8_t* y, std::uint8_t* uv, int stride)
{
    const int w = from.width() & ~1;
    const int h = from.height() & ~1;
    for (int row = 0; row < h; row += 2)
    {
        const std::uint8_t* a = from.pixels() + std::ptrdiff_t(row) * from.stride();
        const std::uint8_t* b = a + from.stride();
        std::uint8_t* ya = y + std::ptrdiff_t(row) * stride;
        std::uint8_t* yb = ya + stride;
        std::uint8_t* c = uv + std::ptrdiff_t(row / 2) * stride;

        const auto luma = [](const std::uint8_t* p)
        {
            return std::uint8_t((p[2] * 11966 + p[1] * 40254 + p[0] * 4064 + (16 << 16) + 32768) >> 16);
        };

        for (int x = 0; x < w; x += 2, a += 8, b += 8, c += 2)
        {
            ya[x] = luma(a);
            ya[x + 1] = luma(a + 4);
            yb[x] = luma(b);
            yb[x + 1] = luma(b + 4);

            const int blue = (a[0] + a[4] + b[0] + b[4]) / 4;
            const int green = (a[1] + a[5] + b[1] + b[5]) / 4;
            const int red = (a[2] + a[6] + b[2] + b[6]) / 4;

            c[0] = byte((-6596 * red - 22189 * green + 28784 * blue + (128 << 16) + 32768) >> 16);
            c[1] = byte((28784 * red - 26145 * green - 2639 * blue + (128 << 16) + 32768) >> 16);
        }
    }
}

std::shared_ptr<Picture> Pixels::fromNv12(const std::uint8_t* y, const std::uint8_t* uv, int stride, int width,
                                          int height)
{
    auto out = std::make_shared<Picture>(width, height);

    for (int row = 0; row < height; ++row)
    {
        const std::uint8_t* l = y + std::ptrdiff_t(row) * stride;
        const std::uint8_t* c = uv + std::ptrdiff_t(row / 2) * stride;
        std::uint8_t* to = out->data() + std::ptrdiff_t(row) * out->stride();
        for (int x = 0; x < width; ++x, to += 4)
        {
            const int luma = (l[x] - 16) * 76309;
            const int u = c[x & ~1] - 128;
            const int v = c[(x & ~1) + 1] - 128;

            to[0] = byte((luma + 138438 * u + 32768) >> 16);
            to[1] = byte((luma - 13975 * u - 34925 * v + 32768) >> 16);
            to[2] = byte((luma + 117489 * v + 32768) >> 16);
            to[3] = 255;
        }
    }

    return out;
}

void Pixels::copy(const std::uint8_t* from, int fromStride, Picture* to, const Rect& area)
{
    const Rect rect = area.clipped(to->width(), to->height());
    for (int y = rect.y; y < rect.y + rect.height; ++y)
    {
        std::memcpy(to->data() + std::ptrdiff_t(y) * to->stride() + rect.x * 4,
                    from + std::ptrdiff_t(y) * fromStride + rect.x * 4, std::size_t(rect.width) * 4);
    }
}

} // namespace updraft::desk
