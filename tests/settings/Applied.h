// +--------------------------------------------------------------------------------------------------+
// | File:        Applied.h                                                                           |
// | Description: What came of applying settings in a test: why it was refused, and the machine's     |
// |              file afterwards.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

using namespace updraft;

struct Applied
{
    std::string why;
    base::Json file;
};
