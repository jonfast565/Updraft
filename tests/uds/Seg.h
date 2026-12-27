// +--------------------------------------------------------------------------------------------------+
// | File:        Seg.h                                                                               |
// | Description: One step of a path into JSON, a key or an index, in the reference implementation.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstring>
#include <string>

namespace reference
{

struct Seg
{
    std::string key;
    int index = -1;

    bool isIndex() const { return index >= 0; }
};

} // namespace reference
