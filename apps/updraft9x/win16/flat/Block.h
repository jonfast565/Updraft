// +--------------------------------------------------------------------------------------------------+
// | File:        Block.h                                                                             |
// | Description: The heap: blocks behind one another in pieces of memory, each with its size; the    |
// |              free ones are found from the front.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// What the programs take from CRTDLL.DLL, which comes with Win32s and NT only.
#define _CRTIMP

#include <cctype>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <cstddef>

#undef isalnum
#undef isdigit
#undef errno

// The heap: blocks behind one another in pieces of memory, each with its size; the free ones are found from the front.
struct Block
{
    std::size_t size; // with this head; the lowest bit: in use
    Block* before;    // in the same piece
};
