// +--------------------------------------------------------------------------------------------------+
// | File:        MacTrust.h                                                                          |
// | Description: macOS judges the chain itself, with its own settings.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <boost/asio/ssl.hpp>

#include <string>

namespace updraft::ws
{

// macOS judges the chain itself, with its own settings.
class MacTrust
{
public:
    static bool apply(boost::asio::ssl::context& ctx, const std::string& host);
};

} // namespace updraft::ws
