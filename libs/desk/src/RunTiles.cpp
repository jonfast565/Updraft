#include "updraft/desk/RunTiles.h"

#include "Steps.h"

namespace updraft::desk
{

void RunTiles::head(std::string* data, std::uint32_t tile, const std::uint32_t* colours, std::size_t count)
{
    for (int i = 0; i < 4; ++i)
    {
        *data += char(tile >> (8 * i));
    }

    *data += char(count);
    *data += char(count >> 8);

    for (std::size_t i = 0; i < count; ++i)
    {
        *data += char(colours[i] >> 16), *data += char(colours[i] >> 8), *data += char(colours[i]);
    }
}

void RunTiles::addPlain(std::string* data, std::uint32_t tile, std::uint32_t colour)
{
    head(data, tile, &colour, 1);
}

bool RunTiles::list(const std::uint32_t* pixels, std::size_t count)
{
    m_find.fill(-1);
    m_count = 0;

    std::uint32_t last = ~0u;
    std::uint8_t number = 0;
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::uint32_t colour = pixels[i];

        if (colour == last)
        {
            m_numbers[i] = number;
            continue;
        }

        const int found = numberOf(colour);

        if (found < 0)
        {
            return false;
        }

        number = std::uint8_t(found);
        last = colour;
        m_numbers[i] = number;
    }

    return true;
}

int RunTiles::numberOf(std::uint32_t colour)
{
    std::size_t at = (colour ^ colour >> 7 ^ colour >> 15) % m_find.size();

    while (m_find[at] >= 0 && m_colours[std::size_t(m_find[at])] != colour)
    {
        at = (at + 1) % m_find.size();
    }

    if (m_find[at] >= 0)
    {
        return m_find[at];
    }

    if (m_count == m_colours.size())
    {
        return -1;
    }

    m_colours[m_count] = colour;
    m_find[at] = std::int16_t(m_count++);
    return m_find[at];
}

void RunTiles::add(std::string* data, std::uint32_t tile, const std::uint32_t* pixels, int width, int height)
{
    if (!list(pixels, std::size_t(width) * std::size_t(height)))
    {
        head(data, tile, nullptr, 0);
        return Steps<std::uint32_t>(data, pixels, width, height, 24).write();
    }

    head(data, tile, m_colours.data(), m_count);

    if (m_count > 1)
    {
        Steps<std::uint8_t>(data, m_numbers.data(), width, height, bitsFor(m_count)).write();
    }
}

void RunTiles::add(std::string* data, std::uint32_t tile, const std::uint8_t* pixels, const std::uint32_t* palette,
                   int width, int height)
{
    const std::size_t count = std::size_t(width) * std::size_t(height);
    std::array<std::int16_t, 256> number;

    number.fill(-1);
    m_count = 0;

    for (std::size_t i = 0; i < count; ++i)
    {
        std::int16_t& n = number[pixels[i]];

        if (n < 0)
        {
            n = std::int16_t(m_count);
            m_colours[m_count++] = palette[pixels[i]] & 0xFFFFFF;
        }

        m_numbers[i] = std::uint8_t(n);
    }

    head(data, tile, m_colours.data(), m_count);

    if (m_count > 1)
    {
        Steps<std::uint8_t>(data, m_numbers.data(), width, height, bitsFor(m_count)).write();
    }
}

} // namespace updraft::desk
