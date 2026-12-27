// +--------------------------------------------------------------------------------------------------+
// | File:        Ent.h                                                                               |
// | Description: One entry of an RPM header, with its type, count and bytes.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstring>
#include <string>

struct Ent
{
    int type = 0;
    int count = 0;
    std::string data;
};
