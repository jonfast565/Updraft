#include "Search.h"

#include "OwnSocket.h"
#include "updraft/discover_net/Network.h"
#include "updraft/discover_net/Seeker.h"

#include <boost/asio.hpp>
#include <string>

namespace updraft::discover
{

namespace asio = boost::asio;

Search::Search(std::string question, const Seeker::Options& options)
    : m_text(std::move(question))
{
    boost::system::error_code ignored;

    OwnSocket::open(m_socket, ignored);
    m_socket.set_option(asio::socket_base::broadcast(true), ignored);
    m_to.insert(asio::ip::address_v4::loopback().to_uint());

    if (options.onlySelf)
    {
        return;
    }

    m_to.insert(asio::ip::address_v4::broadcast().to_uint());

    for (const Network& network : Network::here())
    {
        m_to.insert(network.everybody());
    }
}

std::string Search::next(std::chrono::milliseconds longest)
{
    std::size_t size = 0;

    const auto onAnswer = [&size](boost::system::error_code error, std::size_t received)
    {
        size = error ? 0 : received;
    };

    m_socket.async_receive_from(asio::buffer(m_in), m_from, onAnswer);
    m_io.restart();
    m_io.run_for(longest);

    if (!m_io.stopped())
    {
        boost::system::error_code ignored;

        m_socket.cancel(ignored);
        m_io.run();
    }

    return { m_in.data(), size };
}

} // namespace updraft::discover
