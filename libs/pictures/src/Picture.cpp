#include "updraft/pictures/Picture.h"

#include <png.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace updraft::pictures
{

std::optional<Picture> Picture::fromPng(std::string_view bytes, std::string* why)
{
    png_image image{};
    image.version = PNG_IMAGE_VERSION;

    const auto failed = [&](const std::string& text)
    {
        png_image_free(&image);

        if (why)
        {
            *why = text;
        }

        return std::nullopt;
    };

    if (!png_image_begin_read_from_memory(&image, bytes.data(), bytes.size()))
    {
        return failed("it can't be read as a PNG picture");
    }

    if (image.width == 0 || image.height == 0 || image.width > png_uint_32(kMaxSide) ||
        image.height > png_uint_32(kMaxSide))
    {
        return failed("a picture can be 4096 pixels wide and high");
    }

    image.format = PNG_FORMAT_RGBA;

    Picture out(int(image.width), int(image.height));

    if (!png_image_finish_read(&image, nullptr, out.m_pixels.data(), 0, nullptr))
    {
        return failed("the PNG picture is damaged");
    }

    return out;
}

std::string Picture::toPng() const
{
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = png_uint_32(m_width);
    image.height = png_uint_32(m_height);
    image.format = PNG_FORMAT_RGBA;
    png_alloc_size_t size = 0;

    if (m_width == 0 || !png_image_write_to_memory(&image, nullptr, &size, 0, m_pixels.data(), 0, nullptr))
    {
        return {};
    }

    std::string out(size, '\0');

    if (!png_image_write_to_memory(&image, out.data(), &size, 0, m_pixels.data(), 0, nullptr))
    {
        return {};
    }

    out.resize(size);
    return out;
}

void Picture::set(int x, int y, std::uint8_t red, std::uint8_t green, std::uint8_t blue, std::uint8_t opacity)
{
    const std::size_t currentPlace = place(x, y);

    m_pixels[currentPlace] = char(red);
    m_pixels[currentPlace + 1] = char(green);
    m_pixels[currentPlace + 2] = char(blue);
    m_pixels[currentPlace + 3] = char(opacity);
}

Picture::Sum Picture::sumOf(const Area& area) const
{
    Sum sum;

    for (int y = int(area.top); y < std::min<double>(m_height, std::ceil(area.bottom)); ++y)
    {
        for (int x = int(area.left); x < std::min<double>(m_width, std::ceil(area.right)); ++x)
        {
            addPixel(x, y, area, &sum);
        }
    }

    return sum;
}

void Picture::addPixel(int x, int y, const Area& area, Sum* sum) const
{
    const double part = (std::min<double>(x + 1, area.right) - std::max<double>(x, area.left)) *
                        (std::min<double>(y + 1, area.bottom) - std::max<double>(y, area.top));

    if (part <= 0)
    {
        return;
    }

    const double opaque = part * at(x, y, 3);

    for (int c = 0; c < 3; ++c)
    {
        sum->colours[std::size_t(c)] += opaque * at(x, y, c);
    }

    sum->colours[3] += opaque;
    sum->all += part;
}

void Picture::setAverage(int x, int y, const Sum& sum, Picture* out)
{
    const double opaque = sum.colours[3];

    if (opaque <= 0 || sum.all <= 0)
    {
        return;
    }

    const auto byte = [](double value)
    {
        return std::uint8_t(std::clamp(std::lround(value), 0L, 255L));
    };

    out->set(x, y, byte(sum.colours[0] / opaque), byte(sum.colours[1] / opaque), byte(sum.colours[2] / opaque),
             byte(opaque / sum.all));
}

// Each new pixel is the average of what it covers, counted by how opaque that is, so that nothing invisible colours an
// edge.
Picture Picture::scaled(int width, int height) const
{
    Picture out(width, height);

    const double dx = double(m_width) / width;
    const double dy = double(m_height) / height;
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            const Area area
            {
                x * dx,
                (x + 1) * dx,
                y * dy,
                (y + 1) * dy
            };

            setAverage(x, y, sumOf(area), &out);
        }
    }

    return out;
}

Picture Picture::square(int side) const
{
    if (m_width == 0 || m_height == 0 || side <= 0)
    {
        return {};
    }

    const int longest = std::max(m_width, m_height);

    const auto fit = [&](int one)
    {
        return std::clamp(int(std::lround(double(one) * side / longest)), 1, side);
    };

    const Picture small = scaled(fit(m_width), fit(m_height));

    if (small.m_width == side && small.m_height == side)
    {
        return small;
    }

    Picture out(side, side);

    const int left = (side - small.m_width) / 2;
    const int top = (side - small.m_height) / 2;
    for (int y = 0; y < small.m_height; ++y)
    {
        for (int x = 0; x < small.m_width; ++x)
        {
            out.set(left + x, top + y, small.at(x, y, 0), small.at(x, y, 1), small.at(x, y, 2), small.at(x, y, 3));
        }
    }

    return out;
}

} // namespace updraft::pictures
