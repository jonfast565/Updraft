// The part of Text that needs Unicode's tables. Apart from the rest, so that a program which never asks for it does not
// load utf8proc: the boot helper runs as root and may load nothing but the system's own libraries.
#include "CaseMap.h"
#include "updraft/base/Text.h"

#include <utf8proc.h>
#include <cstdlib>

namespace updraft::base
{

namespace
{

std::u32string codePoints(std::string_view utf8)
{
    const std::u16string in = Text::toUtf16(utf8);
    std::u32string out;

    out.reserve(in.size());

    for (std::size_t i = 0; i < in.size(); ++i)
    {
        char32_t c = in[i];

        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < in.size() && in[i + 1] >= 0xDC00 && in[i + 1] <= 0xDFFF)
        {
            c = 0x10000 + ((c - 0xD800) << 10) + (in[++i] - 0xDC00);
        }

        out += c;
    }

    return out;
}

std::u16string fromCodePoints(const std::u32string& cps)
{
    std::u16string out;

    out.reserve(cps.size());

    for (const char32_t l : cps)
    {
        if (l < 0x10000)
        {
            out += static_cast<char16_t>(l);
        }
        else
        {
            out +=
            {
                static_cast<char16_t>(0xD800 + ((l - 0x10000) >> 10)),
                static_cast<char16_t>(0xDC00 + ((l - 0x10000) & 0x3FF))
            };
        }
    }

    return out;
}

}

std::string Text::lowerUnicode(std::string_view utf8)
{
    std::u32string out;

    for (const char32_t c : codePoints(utf8))
    {
        CaseMap::lower(c, out);
    }

    return fromUtf16(fromCodePoints(out));
}

std::string Text::upperUnicode(std::string_view utf8)
{
    std::u32string out;

    for (const char32_t c : codePoints(utf8))
    {
        CaseMap::upper(c, out);
    }

    return fromUtf16(fromCodePoints(out));
}

namespace
{

std::string normalized(std::string_view utf8, utf8proc_option_t form)
{
    const std::string valid = Text::sanitizeUtf8(utf8);
    utf8proc_uint8_t* out = nullptr;
    const utf8proc_ssize_t result =
        utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(valid.data()), utf8proc_ssize_t(valid.size()), &out,
                     utf8proc_option_t(UTF8PROC_STABLE | form));

    if (result < 0)
    {
        return valid; // only on out-of-memory: valid UTF-8 always maps
    }

    std::string text(reinterpret_cast<const char*>(out), std::size_t(result));

    std::free(out);
    return text;
}

}

std::string Text::nfc(std::string_view utf8)
{
    return normalized(utf8, UTF8PROC_COMPOSE);
}

std::string Text::nfd(std::string_view utf8)
{
    return normalized(utf8, UTF8PROC_DECOMPOSE);
}

bool Text::equalsIgnoreCase(std::string_view a, std::string_view b)
{
    if (a == b)
    {
        return true;
    }

    const std::u32string text = codePoints(a);
    const std::u32string currentCodePoints = codePoints(b);

    if (text.size() != currentCodePoints.size())
    {
        return false;
    }

    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != currentCodePoints[i] && CaseMap::fold(text[i]) != CaseMap::fold(currentCodePoints[i]))
        {
            return false;
        }
    }

    return true;
}

} // namespace updraft::base
