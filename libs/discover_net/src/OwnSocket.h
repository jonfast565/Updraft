// +--------------------------------------------------------------------------------------------------+
// | File:        OwnSocket.h                                                                         |
// | Description: Opens a socket for datagrams that programs started from here don't get: one of them |
// |              would keep the port busy.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <boost/asio.hpp>

#ifndef _WIN32
#include <fcntl.h>
#endif

namespace updraft::discover
{

// Opens a socket for datagrams that programs started from here don't get: one of them would keep the port busy.
class OwnSocket
{
public:
    static void open(boost::asio::ip::udp::socket& socket, boost::system::error_code& error)
    {
        socket.open(boost::asio::ip::udp::v4(), error);

#ifndef _WIN32
        if (!error)
        {
            ::fcntl(socket.native_handle(), F_SETFD, FD_CLOEXEC);
        }
#endif
    }
};

} // namespace updraft::discover
