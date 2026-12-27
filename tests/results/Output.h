// +--------------------------------------------------------------------------------------------------+
// | File:        Output.h                                                                            |
// | Description: The exit code and both outputs of one updraftctl run in the results tests.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

struct Output
{
    int code;
    std::string out;
    std::string err;
};
