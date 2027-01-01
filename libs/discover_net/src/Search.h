// +--------------------------------------------------------------------------------------------------+
// | File:        Search.h                                                                            |
// | Description: One search: its socket, who is asked, and what came back.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/discover_net/Seeker.h"

#include <boost/asio.hpp>
#include <array>
#include <set>
#include <string>

namespace updraft::discover
{

namespace asio = boost::asio;

// One search: its socket, who is asked, and what came back.
class Search
{
public:
    Search(std::string question, const Seeker::Options& options);

    void send(std::uint16_t port)
    {
        for (const std::uint32_t to : m_to)
        {
            boost::system::error_code ignored; // one network that is down doesn't keep the others from being asked

            m_socket.send_to(asio::buffer(m_text), asio::ip::udp::endpoint(asio::ip::address_v4(to), port), 0, ignored);
        }
    }

    // What came within this time, "" = nothing.
    std::string next(std::chrono::milliseconds longest);

private:
    std::string m_text;
    asio::io_context m_io;
    asio::ip::udp::socket m_socket{ m_io };
    asio::ip::udp::endpoint m_from;
    std::set<std::uint32_t> m_to;
    std::array<char, Question::kBytes + 1> m_in{};
};

} // namespace updraft::discover
