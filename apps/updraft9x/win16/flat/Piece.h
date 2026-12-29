// +--------------------------------------------------------------------------------------------------+
// | File:        Piece.h                                                                             |
// | Description: The class Piece                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Block.h"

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

struct Piece
{
    Piece* next;
    Block* free; // where a search begins
    std::size_t size;
};
