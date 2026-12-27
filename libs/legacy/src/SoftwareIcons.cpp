#include "updraft/legacy/SoftwareIcons.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/Release.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace updraft::legacy
{

namespace
{

constexpr int kGlyph = 12;

struct Drawn
{
    std::string_view category;
    std::uint8_t red, green, blue;
    std::array<std::string_view, kGlyph> rows;
};

constexpr Drawn kDrawn[] =
{
    {
        "",
        0x1f,
        0x4f,
        0xb5,
        {
            "............", ".##########.", ".#...##...#.", ".#...##...#.", ".##########.", ".#........#.", ".#........#.",
            ".#........#.", ".#........#.", ".#........#.", ".##########.", "............"
        }
    }, // a box
    {
        "browsers",
        0x1d,
        0x7a,
        0x3c,
        {
            "............", "############", "#.#.#......#", "############", "#..........#", "#..........#", "#..........#",
            "#..........#", "#..........#", "#..........#", "############", "............"
        }
    }, // a window
    {
        "communication",
        0x8a,
        0x3f,
        0xa8,
        {
            "............", ".##########.", "#..........#", "#.########.#", "#..........#", "#.######...#", "#..........#",
            ".###..#####.", "...#.#......", "...##.......", "...#........", "............"
        }
    }, // speech
    {
        "development",
        0x1d,
        0x7a,
        0x3c,
        {
            "............", "............", "...#....#...", "..#......#..", ".#...##...#.", "#....#.....#", "#...##.....#",
            ".#...#....#.", "..#......#..", "...#....#...", "............", "............"
        }
    }, // brackets
    {
        "design",
        0xb0,
        0x30,
        0x3a,
        {
            "..........#.", ".........###", "........###.", ".......###..", "......###...", ".....###....", "....###.....",
            "...###......", "..###.......", ".###........", ".##.........", "............"
        }
    }, // a pencil
    {
        "drivers",
        0x1f,
        0x4f,
        0xb5,
        {
            "............", "############", "#..........#", "#..........#", "#..........#", "#..........#", "#..........#",
            "############", ".....##.....", ".....##.....", "..########..", "............"
        }
    }, // a screen
    {
        "productivity",
        0xa0,
        0x5a,
        0x00,
        {
            "............", ".########...", ".#......##..", ".#......###.", ".#.####...#.", ".#........#.", ".#.######.#.",
            ".#........#.", ".#.######.#.", ".#........#.", ".##########.", "............"
        }
    }, // a page
    {
        "security",
        0x00,
        0x73,
        0x73,
        {
            "............", ".....##.....", ".##########.", ".#........#.", ".#......#.#.", ".#.....#..#.", ".#.#..#...#.",
            "..#.##...#..", "..#......#..", "...#....#...", "....####....", "............"
        }
    }, // a shield
    {
        "utilities",
        0x50,
        0x5a,
        0x6e,
        {
            "............", ".....##.....", "..#.####.#..", "..########..", "...##..##...", ".###....###.", ".###....###.",
            "...##..##...", "..########..", "..#.####.#..", ".....##.....", "............"
        }
    }, // a gear
};

constexpr int kMark = 13;

struct Corner
{
    SoftwareOffer::Mark mark;
    std::uint8_t red, green, blue;
    std::array<std::string_view, kMark> rows;
};

constexpr Corner kCorners[] =
{
    // in colours that every screen has
    {
        SoftwareOffer::Mark::Tick,
        0x00,
        0x80,
        0x00,
        {
            "#############", "#############", "##########oo#", "#########ooo#", "########ooo##", "#oo####ooo###",
            "#ooo##ooo####", "##oooooo#####", "###oooo######", "####oo#######", "#############", "#############",
            "#############"
        }
    },
    {
        SoftwareOffer::Mark::Lock,
        0x00,
        0x00,
        0x80,
        {
            "#############", "####ooooo####", "###oo###oo###", "###oo###oo###", "###oo###oo###", "##ooooooooo##",
            "##ooooooooo##", "##oooo#oooo##", "##oooo#oooo##", "##ooooooooo##", "##ooooooooo##", "#############",
            "#############"
        }
    },
};

// The glyph in a frame, `side` pixels wide.
void draw(const Drawn& d, int side, std::string* out)
{
    const int scale = side / 16;
    const char ink[] = { char(d.red), char(d.green), char(d.blue), char(0xff) };
    for (int y = 0; y < side; ++y)
    {
        for (int x = 0; x < side; ++x)
        {
            const int row = y / scale - 2, column = x / scale - 2;
            const bool inside = row >= 0 && row < kGlyph && column >= 0 && column < kGlyph;
            const bool dark = x == 0 || y == 0 || x == side - 1 || y == side - 1 ||
                              (inside && d.rows[std::size_t(row)][std::size_t(column)] == '#');
            out->append(dark ? std::string_view(ink, 4) : std::string_view("\xff\xff\xff\xff", 4));
        }
    }
}

} // namespace

SoftwareIcons::SoftwareIcons(Host& host, const Config& config, const std::string& folder)
    : m_host(host),
      m_config(config),
      m_folder(host.paths().join(folder, kFolder))
{}

std::string SoftwareIcons::file(const std::string& hash)
{
    return hash.substr(0, 8) + ".raw";
}

void SoftwareIcons::fetch(const std::vector<std::string>& wanted)
{
    if (wanted.empty() || !m_host.makeFolder(m_folder))
    {
        return;
    }

    std::set<std::string> named;

    for (const std::string& hash : wanted)
    {
        named.insert(file(hash));
    }

    for (const Host::Listed& f : m_host.list(m_folder))
    {
        if (!named.count(base::Text::lower(f.name)))
        {
            m_host.remove(m_host.paths().join(m_folder, f.name));
        }
    }

    int fetched = 0, failed = 0; // two in a row: the server is slow or has none, and each costs patience
    for (const std::string& hash : wanted)
    {
        std::string why;
        const auto kept = Files::exists(m_host, path(hash))
                              ? Files::read(m_host, path(hash), SoftwareIcon::kPlainBytes, &why)
                              : std::nullopt;
        if (kept && SoftwareIcon::is(*kept, hash, true))
        {
            continue;
        }

        if (fetched == 0)
        {
            m_host.working("Fetching pictures");
        }

        failed = fetchOne(hash) ? 0 : failed + 1;

        if (++fetched >= kMostAtOnce || failed >= 2)
        {
            return;
        }
    }
}

bool SoftwareIcons::fetchOne(const std::string& hash)
{
    const std::string bytes = Release::icon(m_host, m_config, hash);

    if (!SoftwareIcon::is(bytes, hash, true))
    {
        return false;
    }

    std::string why;
    m_host.remove(path(hash));
    return Files::write(m_host, path(hash), bytes, &why);
}

std::string SoftwareIcons::picture(const std::string& bytes, const std::string& hash, const std::string& category)
{
    return SoftwareIcon::is(bytes, hash, true) ? bytes : drawn(category);
}

// At the lower right, with a white line around it that keeps it apart from the picture.
std::string SoftwareIcons::marked(std::string picture, SoftwareOffer::Mark mark)
{
    const auto it = std::find_if(std::begin(kCorners), std::end(kCorners),
                                 [mark](const Corner& c)
                                 {
                                     return c.mark == mark;
                                 });

    if (it == std::end(kCorners) || picture.size() != SoftwareIcon::kPlainBytes)
    {
        return picture;
    }

    constexpr int side = SoftwareIcon::kLarge, from = side - kMark;
    const char ink[] = { char(it->red), char(it->green), char(it->blue), char(0xff) };
    for (int y = from - 1; y < side; ++y)
    {
        for (int x = from - 1; x < side; ++x)
        {
            const bool dark = y >= from && x >= from && it->rows[std::size_t(y - from)][std::size_t(x - from)] == '#';
            picture.replace(std::size_t(4 * (y * side + x)), 4,
                            dark ? std::string_view(ink, 4) : std::string_view("\xff\xff\xff\xff", 4));
        }
    }

    return picture;
}

void SoftwareIcons::nearest(int (&rgb)[3], Colours colours)
{
    if (colours == Colours::All)
    {
        return;
    }

    if (colours == Colours::BlackAndWhite)
    {
        const int all = (3 * rgb[0] + 6 * rgb[1] + rgb[2]) / 10 < 128 ? 0 : 255;
        rgb[0] = rgb[1] = rgb[2] = all;
        return;
    }

    int best[3] = {}, least = -1;
    const auto offer = [&](int r, int g, int b)
    {
        const int away = (rgb[0] - r) * (rgb[0] - r) + (rgb[1] - g) * (rgb[1] - g) + (rgb[2] - b) * (rgb[2] - b);

        if (least >= 0 && away >= least)
        {
            return;
        }

        least = away;
        best[0] = r;
        best[1] = g;
        best[2] = b;
    };

    for (const int full : { 128, 255 })
    {
        for (int i = 0; i < 8; ++i)
        {
            offer(i & 1 ? full : 0, i & 2 ? full : 0, i & 4 ? full : 0);
        }
    }

    offer(192, 192, 192);
    std::copy(std::begin(best), std::end(best), std::begin(rgb));
}

// What a dot is off by goes to the dots right of it and below it (Floyd and Steinberg).
std::string SoftwareIcons::on(const std::string& picture, int side, SoftwareIcon::Pixel paper, Colours colours)
{
    std::string out;
    std::vector<int> off(std::size_t(3 * (side + 2) * 2));
    const auto at = [&](int row, int x)
    {
        return &off[std::size_t(3 * ((side + 2) * row + x + 1))];
    };

    const auto half = off.size() / 2;
    for (int y = 0; y < side; ++y)
    {
        for (int x = 0; x < side; ++x)
        {
            const SoftwareIcon::Pixel p = SoftwareIcon::at(picture, side, x, y);
            const int from[3] = { p.red, p.green, p.blue }, below[3] = { paper.red, paper.green, paper.blue };
            int wanted[3], got[3];

            for (int c = 0; c < 3; ++c)
            {
                got[c] = wanted[c] =
                    std::clamp((from[c] * p.opacity + below[c] * (255 - p.opacity)) / 255 + at(0, x)[c] / 16, 0, 255);
            }

            nearest(got, colours);

            for (int c = 0; c < 3; ++c)
            {
                const int all = wanted[c] - got[c], error = colours == Colours::Sixteen
                                                                ? all * 3 / 4
                                                                : all; // with so few colours, less of it is calmer
                at(0, x + 1)[c] += 7 * error;
                at(1, x - 1)[c] += 3 * error;
                at(1, x)[c] += 5 * error;
                at(1, x + 1)[c] += error;
                out += char(got[c]);
            }
        }

        std::copy(off.begin() + std::ptrdiff_t(half), off.end(), off.begin());
        std::fill(off.begin() + std::ptrdiff_t(half), off.end(), 0);
    }

    return out;
}

std::string SoftwareIcons::drawn(const std::string& category)
{
    const auto it = std::find_if(std::begin(kDrawn), std::end(kDrawn),
                                 [&](const Drawn& d)
                                 {
                                     return d.category == category;
                                 });
    const Drawn& d = it == std::end(kDrawn) ? kDrawn[0] : *it;
    std::string out;
    out.reserve(SoftwareIcon::kPlainBytes);
    draw(d, SoftwareIcon::kLarge, &out);
    draw(d, SoftwareIcon::kSmall, &out);
    return out;
}

} // namespace updraft::legacy
