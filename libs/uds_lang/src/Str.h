// +--------------------------------------------------------------------------------------------------+
// | File:        Str.h                                                                               |
// | Description: UTF-16 helpers with the meaning Qt's strings gave them.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/uds/Lexer.h"

namespace updraft::uds
{

// UTF-16 helpers with the meaning Qt's strings gave them.
class Str
{
    using U16 = std::u16string;
    using U16View = std::u16string_view;

public:
    static U16 u16(std::string_view s) { return base::Text::toUtf16(s); }

    static std::string u8(U16View s) { return base::Text::fromUtf16(s); }

    static U16 trimmed(U16View s) { return U16(Lexer::trimmed(s)); }

    static bool startsWith(U16View s, U16View p) { return s.substr(0, p.size()) == p; }

    // ASCII letters only: directive names are ASCII, and macro names now fold ASCII case only.
    static U16 lower(U16View s);

    // Up to the first ASCII blank (what QRegularExpression("\\s") splits on without Unicode properties).
    static U16 firstWord(U16View s);

    static U16 replaceAll(U16 s, U16View from, U16View to);

    static std::vector<U16> lines(U16View s);
};

} // namespace updraft::uds
