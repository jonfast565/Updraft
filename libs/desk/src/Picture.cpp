#include "updraft/desk/Picture.h"

#include <algorithm>

namespace updraft::desk
{

// Bilinear, in 1/256 steps: enough for a picture made smaller by a quarter or a half.
std::shared_ptr<Picture> Picture::scaled(const Image& from, int width, int height)
{
    auto out = std::make_shared<Picture>(width, height);

    if (!from.pixels())
    {
        return nullptr;
    }

    std::vector<Between> columns(static_cast<std::size_t>(width));

    for (int x = 0; x < width; ++x)
    {
        columns[std::size_t(x)] = fallsAt(x, width, from.width());
    }

    for (int y = 0; y < height; ++y)
    {
        scaleRow(from, fallsAt(y, height, from.height()), columns, out->data() + std::ptrdiff_t(y) * out->stride());
    }

    return out;
}

Picture::Between Picture::fallsAt(int i, int count, int sourceCount)
{
    const std::int64_t most =
        std::max<std::int64_t>(0, (std::int64_t(2 * i + 1) * sourceCount * 256 / (2 * count)) - 128);
    const int at = std::min(int(most >> 8), sourceCount - 1);

    return { at, std::min(at + 1, sourceCount - 1), std::uint32_t(most & 255) };
}

void Picture::scaleRow(const Image& from, const Between& row, const std::vector<Between>& columns, std::uint8_t* to)
{
    const std::uint8_t* upper = from.pixels() + std::ptrdiff_t(row.at) * from.stride();
    const std::uint8_t* lower = from.pixels() + std::ptrdiff_t(row.next) * from.stride();
    const std::uint32_t lowerPart = row.part;
    for (const Between& column : columns)
    {
        const std::uint32_t part = column.part;
        for (int k = 0; k < 4; ++k)
        {
            const std::uint32_t top = upper[column.at * 4 + k] * (256 - part) + upper[column.next * 4 + k] * part;
            const std::uint32_t low = lower[column.at * 4 + k] * (256 - part) + lower[column.next * 4 + k] * part;

            *to++ = std::uint8_t((top * (256 - lowerPart) + low * lowerPart) >> 16);
        }
    }
}

} // namespace updraft::desk
