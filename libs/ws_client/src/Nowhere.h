// +--------------------------------------------------------------------------------------------------+
// | File:        Nowhere.h                                                                           |
// | Description: An address nothing can be opened at.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ClientImpl.h"
#include "updraft/ws_client/Client.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

namespace updraft::ws
{

// An address nothing can be opened at.
class Nowhere final : public Client::Impl
{
    void connect() override { over("unreachable"); }

    void write() override {}

    void sayGoodbye() override { m_io.stop(); }
};

} // namespace updraft::ws
