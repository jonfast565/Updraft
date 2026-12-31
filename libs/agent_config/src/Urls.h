// +--------------------------------------------------------------------------------------------------+
// | File:        Urls.h                                                                              |
// | Description: Tells whether a URL points at this computer itself, where plain HTTP is allowed.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Url.h"

namespace updraft::agent
{

class Urls
{
public:
    static bool loopbackHttp(const base::Url& u) { return u.scheme() == "http" && loopback(u); }

    static bool loopback(const base::Url& u) { return u.host() == "127.0.0.1" || u.host() == "localhost"; }
};

} // namespace updraft::agent
