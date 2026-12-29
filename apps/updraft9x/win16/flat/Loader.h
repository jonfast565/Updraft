// +--------------------------------------------------------------------------------------------------+
// | File:        Loader.h                                                                            |
// | Description: The class Loader                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstring>
#include <windows.h>

namespace updraft::win16
{

class Loader
{
public:
    static bool run();

private:
    static char* load(const IMAGE_NT_HEADERS32& head, const IMAGE_SECTION_HEADER* parts);
    static void move(char* at, const IMAGE_NT_HEADERS32& head);
    static bool link(char* at, const IMAGE_NT_HEADERS32& head);
    static bool fail(const char* why, const char* what = "");
};

} // namespace updraft::win16
