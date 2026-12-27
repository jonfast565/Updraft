#include "updraft/model/ApproverLabel.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdio>

namespace updraft
{

using base::Text;

namespace
{

// Valid UTF-8 as code points.
std::u32string codePoints(std::string_view utf8)
{
    const std::u16string units = Text::toUtf16(utf8);
    std::u32string out;

    for (std::size_t i = 0; i < units.size(); ++i)
    {
        const char32_t c = units[i];
        const bool pair = c >= 0xD800 && c < 0xDC00 && i + 1 < units.size();
        out.push_back(pair ? 0x10000 + ((c - 0xD800) << 10) + (char32_t(units[++i]) - 0xDC00) : c);
    }

    return out;
}

std::string utf8Of(char32_t c)
{
    if (c < 0x10000)
    {
        return Text::fromUtf16(std::u16string(1, char16_t(c)));
    }

    const char16_t pair[] = { char16_t(0xD800 + ((c - 0x10000) >> 10)), char16_t(0xDC00 + ((c - 0x10000) & 0x3FF)) };
    return Text::fromUtf16(std::u16string_view(pair, 2));
}

} // namespace

// Characters that show nothing, reorder what is around them, or pass for a space or a line break.
bool ApproverLabel::misleading(char32_t c)
{
    struct Range
    {
        char32_t from, to;
    };

    static constexpr Range kRanges[] =
    {
        {
            0x0000,
            0x001F
        },
        {
            0x007F,
            0x009F
        },
        {
            0x00AD,
            0x00AD
        },
        {
            0x034F,
            0x034F
        },
        {
            0x061C,
            0x061C
        },
        {
            0x115F,
            0x1160
        },
        {
            0x17B4,
            0x17B5
        },
        {
            0x180B,
            0x180F
        },
        {
            0x200B,
            0x200F
        },
        {
            0x2028,
            0x202E
        },
        {
            0x2060,
            0x206F
        },
        {
            0x2800,
            0x2800
        },
        {
            0x3164,
            0x3164
        },
        {
            0xD800,
            0xDFFF
        },
        {
            0xFE00,
            0xFE0F
        },
        {
            0xFEFF,
            0xFEFF
        },
        {
            0xFFA0,
            0xFFA0
        },
        {
            0xFFF0,
            0xFFFB
        },
        {
            0xFFFE,
            0xFFFF
        },
        {
            0x1BCA0,
            0x1BCA3
        },
        {
            0x1D173,
            0x1D17A
        },
        {
            0xE0000,
            0xE0FFF
        },
    };

    return std::any_of(std::begin(kRanges), std::end(kRanges),
                       [c](const Range& r)
                       {
                           return c >= r.from && c <= r.to;
                       });
}

bool ApproverLabel::valid(std::string_view label)
{
    if (label.empty() || Text::utf16Length(label) > kMaxLength)
    {
        return false;
    }

    if (Text::sanitizeUtf8(label) != label || Text::trimmedUnicode(label) != label)
    {
        return false;
    }

    const std::u32string points = codePoints(label);
    return std::none_of(points.begin(), points.end(),
                        [](char32_t c)
                        {
                            return misleading(c) || c == 0xFFFD;
                        });
}

std::string ApproverLabel::folded(std::string_view label)
{
    std::string out;

    bool space = false;
    for (const char32_t c : codePoints(Text::lowerUnicode(Text::nfc(label))))
    {
        if (Text::isUnicodeSpace(c))
        {
            space = true;
            continue;
        }

        if (space && !out.empty())
        {
            out += ' ';
        }

        space = false;
        out += utf8Of(c);
    }

    return Text::nfc(out);
}

std::string ApproverLabel::revealed(std::string_view text)
{
    std::string out;

    for (const char32_t c : codePoints(Text::sanitizeUtf8(text)))
    {
        if (c == U'\n' || c == U'\t' || !misleading(c))
        {
            out += utf8Of(c);
            continue;
        }

        char code[16];
        std::snprintf(code, sizeof code, "<U+%04X>", unsigned(c));
        out += code;
    }

    return out;
}

} // namespace updraft
