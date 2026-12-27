#include "updraft/desk/Picture.h"

#include <algorithm>

namespace updraft::desk
{

// Bilinear, in 1/256 steps: enough for a picture made smaller by a quarter or a half.
std::shared_ptr<Picture> Picture::scaled(const Image& from, int width, int height)
{
    auto out = std::make_shared<Picture>(width, height);
    const std::uint8_t* src = from.pixels();

    if (!src)
    {
        return nullptr;
    }

    struct Column
    {
        int at;
        int next;
        std::uint32_t part;
    };

    std::vector<Column> columns(static_cast<std::size_t>(width));
    const auto map = [](int i, int n, int m)
    {
        // where output pixel i of n falls among m
        const std::int64_t most = std::max<std::int64_t>(0, (std::int64_t(2 * i + 1) * m * 256 / (2 * n)) - 128);
        const int at = std::min(int(most >> 8), m - 1);
        return Column
        {
            at,
            std::min(at + 1, m - 1),
            std::uint32_t(most & 255)
        };
    };

    for (int x = 0; x < width; ++x)
    {
        columns[std::size_t(x)] = map(x, width, from.width());
    }

    for (int y = 0; y < height; ++y)
    {
        const Column column = map(y, height, from.height());
        const std::uint8_t* a = src + std::ptrdiff_t(column.at) * from.stride();
        const std::uint8_t* b = src + std::ptrdiff_t(column.next) * from.stride();
        std::uint8_t* to = out->data() + std::ptrdiff_t(y) * out->stride();
        for (const Column& c : columns)
        {
            for (int k = 0; k < 4; ++k)
            {
                const std::uint32_t top = a[c.at * 4 + k] * (256 - c.part) + a[c.next * 4 + k] * c.part;
                const std::uint32_t low = b[c.at * 4 + k] * (256 - c.part) + b[c.next * 4 + k] * c.part;
                *to++ = std::uint8_t((top * (256 - column.part) + low * column.part) >> 16);
            }
        }
    }

    return out;
}

} // namespace updraft::desk
