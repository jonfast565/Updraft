// +--------------------------------------------------------------------------------------------------+
// | File:        ProxyAddress.h                                                                      |
// | Description: http://user:password@host:port and socks5://..., in parts.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

namespace updraft::settings
{

// http://user:password@host:port and socks5://..., in parts.
class ProxyAddress
{
public:
    static base::Json parts(const std::string& address);

    static std::string address(const base::Json& o);

private:
    static std::string encoded(const std::string& s);
};

} // namespace updraft::settings
