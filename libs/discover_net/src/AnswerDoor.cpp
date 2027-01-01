#include "updraft/discover_net/AnswerDoor.h"

#include "AnswerLimit.h"
#include "OwnSocket.h"
#include "updraft/discover_net/Network.h"

#include <boost/asio.hpp>

#include <algorithm>
#include <array>

namespace updraft::discover
{

namespace asio = boost::asio;
using asio::ip::udp;
using boost::system::error_code;

class AnswerDoor::Impl
{
public:
    explicit Impl(Handler handler)
        : m_handler(std::move(handler))
    {}

    bool open(std::uint16_t port, bool onlySelf, std::string* err)
    {
        error_code error;
        const udp::endpoint at(onlySelf ? asio::ip::address_v4::loopback() : asio::ip::address_v4::any(), port);

        OwnSocket::open(m_socket, error);

        if (!error)
        {
            m_socket.bind(at, error);
        }

        if (error)
        {
            *err = "UDP port " + std::to_string(port) + ": " + error.message();

            return false;
        }

        m_port = m_socket.local_endpoint(error).port();
        receive();
        return true;
    }

    void run() { m_io.run(); }

    void end() { m_io.stop(); }

    std::uint16_t port() const { return m_port; }

private:
    void receive()
    {
        const auto onQuestion = [this](error_code error, std::size_t size)
        {
            if (error == asio::error::operation_aborted)
            {
                return;
            }

            if (!error)
            {
                answer({ m_in.data(), size });
            }

            receive(); // an error is about an earlier answer that reached nobody
        };

        m_socket.async_receive_from(asio::buffer(m_in), m_from, onQuestion);
    }

    void answer(std::string_view datagram)
    {
        const std::uint32_t from = m_from.address().to_v4().to_uint();
        const auto question = Question::parse(datagram);

        if (!question || !isNear(from) || !m_limit.take(std::chrono::steady_clock::now()))
        {
            return;
        }

        const auto here = addressFor(m_from);
        const std::string text = here ? m_handler(*question, { here->to_string(), isSelf(from) }) : std::string();
        error_code ignored;
        if (!text.empty() && text.size() <= datagram.size())
        {
            m_socket.send_to(asio::buffer(text), m_from, 0, ignored);
        }
    }

    static bool isSelf(std::uint32_t from)
    {
        const auto networks = Network::here();

        const auto isMine = [from](const Network& network)
        {
            return network.address == from;
        };

        return Network::isLoopback(from) || std::ranges::any_of(networks, isMine);
    }

    static bool isNear(std::uint32_t from)
    {
        const auto networks = Network::here();

        const auto holds = [from](const Network& network)
        {
            return network.holds(from);
        };

        return Network::isLoopback(from) || std::ranges::any_of(networks, holds);
    }

    // The system says it: a socket to there has this end.
    std::optional<asio::ip::address> addressFor(const udp::endpoint& to)
    {
        error_code error;
        udp::socket probe(m_io);

        OwnSocket::open(probe, error);

        if (!error)
        {
            probe.connect(to, error);
        }

        const auto mine = error ? udp::endpoint() : probe.local_endpoint(error);

        return error ? std::nullopt : std::optional(mine.address());
    }

    Handler m_handler;
    asio::io_context m_io;
    udp::socket m_socket{ m_io };
    udp::endpoint m_from;
    std::array<char, Question::kBytes + 1> m_in{}; // one more: a longer one is no question
    AnswerLimit m_limit;
    std::uint16_t m_port = 0;
};

AnswerDoor::AnswerDoor() = default;

AnswerDoor::~AnswerDoor()
{
    stop();
}

bool AnswerDoor::start(std::uint16_t port, bool onlySelf, Handler handler, std::string* err)
{
    stop();

    auto door = std::make_unique<Impl>(std::move(handler));

    if (!door->open(port, onlySelf, err))
    {
        return false;
    }

    d = std::move(door);

    const auto work = [this]
    {
        d->run();
    };

    m_thread.start(work);
    return true;
}

void AnswerDoor::stop()
{
    if (!d)
    {
        return;
    }

    d->end();
    m_thread.stop();
    d.reset();
}

std::uint16_t AnswerDoor::port() const
{
    return d ? d->port() : 0;
}

} // namespace updraft::discover
