// +--------------------------------------------------------------------------------------------------+
// | File:        Chars.h                                                                             |
// | Description: Character classes over UTF-16 units.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cmath>
#include <cstdio>

namespace updraft::fleet
{

// Character classes over UTF-16 units. Only ASCII letters and digits start words and numbers.
class Chars
{
public:
    static bool space(char16_t c) // Unicode White_Space
    {
        return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 ||
               (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
    }

    static bool digit(char16_t c) { return c >= u'0' && c <= u'9'; }

    static bool letter(char16_t c) { return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z'); }

    static bool word(char16_t c) { return letter(c) || digit(c) || c == u'.' || c == u'_' || c == u'-' || c == u'+'; }

    static bool highSurrogate(char16_t c) { return c >= 0xD800 && c <= 0xDBFF; }
};

} // namespace updraft::fleet
