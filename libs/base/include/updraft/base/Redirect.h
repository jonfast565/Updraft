// +--------------------------------------------------------------------------------------------------+
// | File:        Redirect.h                                                                          |
// | Description: One policy for every HTTP redirect Updraft follows.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <string>
#include <string_view>

namespace updraft::base
{

// One policy for every HTTP redirect Updraft follows. Only http and https targets are allowed, https never
// downgrades to http, and the Authorization header is dropped once the chain leaves the origin it started at.
class UPDRAFT_BASE_EXPORT Redirect
{
public:
    struct Decision
    {
        bool allowed = false;
        bool stripAuth = false; // drop Authorization: the target leaves the original origin
        std::string target;     // absolute URL to request next
        std::string reason;     // why it was refused
    };

    // `origin` is the URL of the first request in the chain, `from` the response that redirected, `location` the raw
    // Location header (relative references resolve against `from`).
    static Decision check(std::string_view origin, std::string_view from, std::string_view location);
    static constexpr int kMaxHops = 10;
};

} // namespace updraft::base
