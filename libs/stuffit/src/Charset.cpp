#include "updraft/stuffit/Charset.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace updraft::legacy
{

namespace
{

constexpr std::uint16_t kMacRoman[] =
{
    // 0x80 to 0xff
    0x00c4, 0x00c5, 0x00c7, 0x00c9, 0x00d1, 0x00d6, 0x00dc, 0x00e1, 0x00e0, 0x00e2, 0x00e4, 0x00e3, 0x00e5,
    0x00e7, 0x00e9, 0x00e8, 0x00ea, 0x00eb, 0x00ed, 0x00ec, 0x00ee, 0x00ef, 0x00f1, 0x00f3, 0x00f2, 0x00f4,
    0x00f6, 0x00f5, 0x00fa, 0x00f9, 0x00fb, 0x00fc, 0x2020, 0x00b0, 0x00a2, 0x00a3, 0x00a7, 0x2022, 0x00b6,
    0x00df, 0x00ae, 0x00a9, 0x2122, 0x00b4, 0x00a8, 0x2260, 0x00c6, 0x00d8, 0x221e, 0x00b1, 0x2264, 0x2265,
    0x00a5, 0x00b5, 0x2202, 0x2211, 0x220f, 0x03c0, 0x222b, 0x00aa, 0x00ba, 0x03a9, 0x00e6, 0x00f8, 0x00bf,
    0x00a1, 0x00ac, 0x221a, 0x0192, 0x2248, 0x2206, 0x00ab, 0x00bb, 0x2026, 0x00a0, 0x00c0, 0x00c3, 0x00d5,
    0x0152, 0x0153, 0x2013, 0x2014, 0x201c, 0x201d, 0x2018, 0x2019, 0x00f7, 0x25ca, 0x00ff, 0x0178, 0x2044,
    0x20ac, 0x2039, 0x203a, 0xfb01, 0xfb02, 0x2021, 0x00b7, 0x201a, 0x201e, 0x2030, 0x00c2, 0x00ca, 0x00c1,
    0x00cb, 0x00c8, 0x00cd, 0x00ce, 0x00cf, 0x00cc, 0x00d3, 0x00d4, 0xf8ff, 0x00d2, 0x00da, 0x00db, 0x00d9,
    0x0131, 0x02c6, 0x02dc, 0x00af, 0x02d8, 0x02d9, 0x02da, 0x00b8, 0x02dd, 0x02db, 0x02c7
};
constexpr std::uint16_t kWindows1252[] =
{
    // 0x80 to 0x9f; the rest is Latin-1
    0x20ac, 0x0000, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
    0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x0000, 0x017d, 0x0000,
    0x0000, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
    0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x0000, 0x017e, 0x0178
};
constexpr std::uint16_t kRiscOs[] =
{
    // 0x80 to 0x9f; the rest is Latin-1
    0x20ac, 0x0174, 0x0175, 0x0000, 0x0000, 0x0176, 0x0177, 0x0000,
    0x21e6, 0x21e8, 0x21e9, 0x21e7, 0x2026, 0x2122, 0x2030, 0x2022,
    0x2018, 0x2019, 0x2039, 0x203a, 0x201c, 0x201d, 0x201e, 0x2013,
    0x2014, 0x2212, 0x0152, 0x0153, 0x2020, 0x2021, 0xfb01, 0xfb02
};

template <std::size_t N>
char find(const std::uint16_t (&table)[N], char32_t c)
{
    const auto it = std::find(std::begin(table), std::end(table), c);

    return it == std::end(table) ? '?' : char(0x80 + (it - std::begin(table)));
}

} // namespace

// One character; U+FFFD for a byte that is not UTF-8.
char32_t Charset::next(std::string_view text, std::size_t* at)
{
    const auto lead = static_cast<unsigned char>(text[(*at)++]);

    if (lead < 0x80)
    {
        return lead;
    }

    const int more = lead >= 0xf0 ? 3 : lead >= 0xe0 ? 2 : 1;

    if (lead < 0xc2 || lead > 0xf4 || *at + std::size_t(more) > text.size())
    {
        return 0xfffd;
    }

    char32_t c = lead & (0x3f >> more);

    for (int i = 0; i < more; ++i)
    {
        const auto b = static_cast<unsigned char>(text[*at + std::size_t(i)]);

        if ((b & 0xc0) != 0x80)
        {
            return 0xfffd;
        }

        c = c << 6 | (b & 0x3f);
    }

    *at += std::size_t(more);
    return c;
}

char Charset::encode(char32_t c, Name to)
{
    if (c == 0)
    {
        return '?';
    }

    if (c < 0x80)
    {
        return char(c);
    }

    if (to == Name::MacRoman)
    {
        return find(kMacRoman, c);
    }

    if (to == Name::Windows1252 || to == Name::RiscOsLatin1)
    {
        const bool latin = c >= 0xa0 && c <= 0xff;

        return latin ? char(c) : to == Name::Windows1252 ? find(kWindows1252, c) : find(kRiscOs, c);
    }

    return '?';
}

char32_t Charset::decode(char c, Name from)
{
    const auto b = static_cast<unsigned char>(c);
    char32_t found = b < 0x80 ? b : 0;

    if (b >= 0x80 && from == Name::MacRoman)
    {
        found = kMacRoman[b - 0x80];
    }

    if (b >= 0x80 && from == Name::Windows1252)
    {
        found = b < 0xa0 ? kWindows1252[b - 0x80] : b;
    }

    if (b >= 0x80 && from == Name::RiscOsLatin1)
    {
        found = b < 0xa0 ? kRiscOs[b - 0x80] : b;
    }

    return found == 0 ? U'?' : found;
}

std::string Charset::toUtf8(std::string_view text, Name from)
{
    if (base::Text::sanitizeUtf8(text) == text)
    {
        return std::string(text);
    }

    std::string out;

    for (const char byte : text)
    {
        const char32_t c = decode(byte, from); // never above 0xffff in these

        if (c < 0x80)
        {
            out += char(c);
            continue;
        }

        if (c >= 0x800)
        {
            out += char(0xe0 | c >> 12);
        }

        out += char(c >= 0x800 ? 0x80 | (c >> 6 & 0x3f) : 0xc0 | c >> 6);
        out += char(0x80 | (c & 0x3f));
    }

    return out;
}

std::string Charset::plainSigns(std::string text)
{
    static constexpr struct
    {
        const char* sign;
        const char* plain;
    } kApproves[] =
    {
        { "\u2018", "'" },
        { "\u2019", "'" },
        { "\u201c", "\"" },
        { "\u201d", "\"" },
        { "\u2013", "-" },
        { "\u2014", "-" },
        { "\u2022", "-" },
        { "\u2026", "..." },
        { "\u2122", "(TM)" },
        { "\u20ac", "EUR" }
    };

    for (const auto& s : kApproves)
    {
        text = base::Text::replaceAll(text, s.sign, s.plain);
    }

    return text;
}

std::string Charset::display(std::string_view text, Name on)
{
    const std::string all = toUtf8(text, on);

    return fromUtf8(on == Name::MacRoman || on == Name::RiscOsLatin1 ? all : plainSigns(all), on);
}

std::string Charset::fromUtf8(std::string_view text, Name to)
{
    std::string out;

    for (std::size_t at = 0; at < text.size();)
    {
        out += encode(next(text, &at), to);
    }

    return out;
}

} // namespace updraft::legacy
