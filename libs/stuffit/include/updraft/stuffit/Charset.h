// +--------------------------------------------------------------------------------------------------+
// | File:        Charset.h                                                                           |
// | Description: Between UTF-8, which signed documents and the records are in, and the one-byte      |
// |              characters an old system draws and answers in.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Export.h"

#include <string>
#include <string_view>

namespace updraft::legacy
{

// Between UTF-8, which signed documents and the records are in, and the one-byte characters an old system draws and
// answers in.
class UPDRAFT_STUFFIT_EXPORT Charset
{
public:
    enum class Name
    {
        Ascii,
        Windows1252,
        MacRoman,
        RiscOsLatin1
    };
    static std::string fromUtf8(std::string_view text, Name to); // what it has no character for becomes "?"
    static std::string toUtf8(std::string_view text,
                              Name from); // what a system said; text that is UTF-8 already stays as it is
    // For a window: Windows 95's font has no dashes, bullets or curly quotes, though its characters do, so they become
    // plain ones.
    static std::string display(std::string_view text, Name on);

private:
    static std::string plainSigns(std::string text);
    static char32_t next(std::string_view text, std::size_t* at);
    static char encode(char32_t c, Name to);
    static char32_t decode(char c, Name from);
};

} // namespace updraft::legacy
