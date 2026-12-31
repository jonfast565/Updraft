// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsTrust.h                                                                      |
// | Description: Windows: the roots of its store.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <boost/asio/ssl.hpp>

#include <string>

namespace updraft::ws
{

// Windows: the roots of its store.
class WindowsTrust
{
public:
    static bool apply(boost::asio::ssl::context& ctx, const std::string& host);
};

} // namespace updraft::ws
