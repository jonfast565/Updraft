// +--------------------------------------------------------------------------------------------------+
// | File:        Ran.h                                                                               |
// | Description: The exit code and output of a program run by the Mac packaging tests.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

struct Ran
{
    int code = -1;
    std::string out;
};
