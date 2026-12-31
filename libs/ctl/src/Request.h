// +--------------------------------------------------------------------------------------------------+
// | File:        Request.h                                                                           |
// | Description: The request one sub-command makes: an IPC method and its parameters.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <cstdio>

using namespace updraft;

// The request one sub-command makes: an IPC method and its parameters.
struct Request
{
    std::string method;
    base::Json params = base::Json::Object();
};
