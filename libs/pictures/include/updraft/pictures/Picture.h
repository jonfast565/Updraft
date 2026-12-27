// +--------------------------------------------------------------------------------------------------+
// | File:        Picture.h                                                                           |
// | Description: Pixels in memory: red, green, blue and opacity, row after row.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/pictures/Export.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::pictures
{

// Pixels in memory: red, green, blue and opacity, row after row.
class UPDRAFT_PICTURES_EXPORT Picture
{
public:
    static constexpr int kMaxSide = 4096;

    Picture() = default;

    Picture(int width, int height)
        : m_width(width),
          m_height(height),
          m_pixels(std::size_t(width) * std::size_t(height) * 4, '\0')
    {}

    static std::optional<Picture> fromPng(std::string_view bytes,
                                          std::string* why); // sizes are checked before anything is decoded
    std::string toPng() const;                               // "" when that fails

    int width() const { return m_width; }

    int height() const { return m_height; }

    const std::string& pixels() const { return m_pixels; }

    std::uint8_t at(int x, int y, int channel) const
    {
        return static_cast<std::uint8_t>(m_pixels[place(x, y) + std::size_t(channel)]);
    }

    void set(int x, int y, std::uint8_t red, std::uint8_t green, std::uint8_t blue, std::uint8_t opacity);

    // The whole picture in a square of this size, in its middle, with nothing around it.
    Picture square(int side) const;

private:
    // What one new pixel covers of this picture.
    struct Area
    {
        double left;
        double right;
        double top;
        double bottom;
    };

    struct Sum
    {
        std::array<double, 4> colours{}; // red, green and blue counted by how opaque they are, and that
        double all = 0;                  // how much was added up
    };

    std::size_t place(int x, int y) const { return (std::size_t(y) * std::size_t(m_width) + std::size_t(x)) * 4; }

    Picture scaled(int width, int height) const;
    Sum sumOf(const Area& area) const;
    void addPixel(int x, int y, const Area& area, Sum* sum) const;
    static void setAverage(int x, int y, const Sum& sum, Picture* out);

    int m_width = 0;
    int m_height = 0;
    std::string m_pixels;
};

} // namespace updraft::pictures
