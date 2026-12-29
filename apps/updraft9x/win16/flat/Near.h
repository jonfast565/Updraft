// +--------------------------------------------------------------------------------------------------+
// | File:        Near.h                                                                              |
// | Description: The class Near                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../boot.h"
#include "Arg.h"
#include "Registers.h"

#include <cstddef>

// How the 32-bit side calls 16-bit Windows: every argument says what it is, and a pointer goes through a selector of
// its own.

namespace updraft::win16
{

class Near
{
public:
    static Boot& boot();
    static std::uint32_t call(std::uint32_t function, const Arg* args, std::size_t count);
    static bool dos(Registers& r, const void* path = nullptr, const void* second = nullptr); // DS:DX, ES:DI
    static bool dpmi(Registers& r);
    static void* flat(std::uint32_t far16); // what a pointer of Windows points to
    static std::uint32_t
    through(const void* p,
            int which); // for Windows, until the next with the same number: 0 and 1 DOS, 2 a moment, 3 to 9 a dialog
    static void* memory(std::size_t size);   // whole pieces from Windows
    [[noreturn]] static void quit(int code); // gives everything back
    static std::uint32_t module(const char* name);
    static void trace(const char* text, std::uint32_t n = 0);
};

const void* exported(const char* dll, const char* name);
void standardFiles();

} // namespace updraft::win16
