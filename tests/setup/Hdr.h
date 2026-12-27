// +--------------------------------------------------------------------------------------------------+
// | File:        Hdr.h                                                                               |
// | Description: An RPM header read back from a built package: entries by tag, and the bytes the     |
// |              digests cover.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Ent.h"

#include <map>
#include <string>

struct Hdr
{
    std::map<int, Ent> e;
    std::string raw; // the whole header, as the digests cover it
    int end = 0;
};
