// +--------------------------------------------------------------------------------------------------+
// | File:        ArMember.h                                                                          |
// | Description: One file inside an ar archive, as read back out of a Linux package.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstring>
#include <string>

struct ArMember
{
    std::string name;
    std::string data;
};
