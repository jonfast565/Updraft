// +--------------------------------------------------------------------------------------------------+
// | File:        Says.h                                                                              |
// | Description: What a machine says.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

using namespace updraft;

// What a machine says.
struct Says
{
    std::vector<std::string> groups;
    std::vector<std::string> has;
    base::Json missing = base::Json::Object{};
    double free = 100; // GB; less than 0: it doesn't say
    bool tells = true;
};
