// +--------------------------------------------------------------------------------------------------+
// | File:        Calls.h                                                                             |
// | Description: Windows' functions that take text exist twice: NT's know every language, those of   |
// |              Windows 95 to Me only the computer's own.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

namespace updraft::plain_setup
{

// Windows' functions that take text exist twice: NT's know every language, those of Windows 95 to Me only the
// computer's own. Text is UTF-8 everywhere else in this program.
class Calls
{
public:
    static bool isNt() { return (GetVersion() & 0x80000000) == 0; }

    static std::wstring wide(const std::string& utf8);
    static std::string ansi(const std::string& utf8);
    static bool isShown(const std::string& utf8); // this Windows can write all of it
    static std::string utf8(const std::wstring& text);
    static std::string fromAnsi(const std::string& text);

    // One of the two with a text as its first argument, and what comes after it.
    template <typename W, typename A, typename... Rest>
    static auto one(W forNt, A for95, const std::string& text, Rest... rest)
    {
        return isNt() ? forNt(wide(text).c_str(), rest...) : for95(ansi(text).c_str(), rest...);
    }

    static std::string programFile(); // where this program is
    static void setText(HWND window, const std::string& text);
    static std::string textOf(HWND window);
};

} // namespace updraft::plain_setup
