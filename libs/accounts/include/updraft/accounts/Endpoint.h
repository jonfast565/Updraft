// +--------------------------------------------------------------------------------------------------+
// | File:        Endpoint.h                                                                          |
// | Description: One endpoint of the fleet server's API, as method and path pattern, and who may     |
// |              call it.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Access.h"
#include "updraft/accounts/Export.h"

#include <string_view>

namespace updraft::accounts
{

struct Endpoint
{
    // "*" in a pattern stands for one path segment
    std::string_view method;
    std::string_view pattern;
    Access access;
};

} // namespace updraft::accounts
