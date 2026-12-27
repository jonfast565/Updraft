// +--------------------------------------------------------------------------------------------------+
// | File:        CtlResult.h                                                                         |
// | Description: The exit code, output and error output of one run of updraftctl in the publishing   |
// |              tests.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

struct CtlResult
{
    int code = -1;
    std::string out;
    std::string err;
};
