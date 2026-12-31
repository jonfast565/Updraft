// +--------------------------------------------------------------------------------------------------+
// | File:        FileTrust.h                                                                         |
// | Description: Linux and Haiku: a file of root certificates.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <boost/asio/ssl.hpp>

#include <string>

namespace updraft::ws
{

// Linux and Haiku: a file of root certificates.
class FileTrust
{
public:
    static bool apply(boost::asio::ssl::context& ctx, const std::string& host);
};

} // namespace updraft::ws
