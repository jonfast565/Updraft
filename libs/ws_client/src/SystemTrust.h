// +--------------------------------------------------------------------------------------------------+
// | File:        SystemTrust.h                                                                       |
// | Description: Which servers a TLS connection believes: the certificates this system trusts, for   |
// |              exactly this host name.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <boost/asio/ssl.hpp>

#include <string>

namespace updraft::ws
{

// Which servers a TLS connection believes: the certificates this system trusts, for exactly this host name.
class SystemTrust
{
public:
    static bool apply(boost::asio::ssl::context& ctx, const std::string& host);
};

} // namespace updraft::ws
