// +--------------------------------------------------------------------------------------------------+
// | File:        Object.h                                                                            |
// | Description: The class Object                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win16
{

struct Object
{
    enum Kind
    {
        Free,
        File,
        Find,
        Program,
        Event
    };

    Kind kind;
    int number; // a file's, or a program's task
    int code;   // how a program ended
    char path[MAX_PATH];
    unsigned char search[44];
    bool first;
};

} // namespace updraft::win16
