#include "updraft/legacy/DeskWire.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Download.h"

#include <utility>

namespace updraft::legacy
{

using base::Crypto;
using base::Text;

std::unique_ptr<DeskWire> DeskWire::open(Host& host, const Address& place, const std::string& sealed,
                                         const std::string& link, LineProof proof, std::string* why)
{
    const Address server = host.wayTo(place); // it may have moved

    if (server.kind() == Address::Kind::Http && host.proxyFor(server.server()))
    {
        *why = "the proxy only passes single requests on";

        return nullptr;
    }

    auto connection = Download::connected(host, server, why);

    if (!connection)
    {
        return nullptr;
    }

    if (connection->ready() == Stream::Ready::Unknown)
    {
        *why = "this system cannot tell whether something has come";

        return nullptr;
    }

    const std::string port = server.port() == server.usualPort() ? "" : ":" + std::to_string(server.port());
    const std::string ask =
        "GET " + server.path() + " HTTP/1.1\r\nHost: " + server.server() + port +
        "\r\nUser-Agent: Updraft\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n" +
        "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: " + Crypto::toBase64(Crypto::sha256(link).substr(0, 16)) +
        "\r\n" + LineProof::kHeader + ": " + Crypto::toBase64(sealed) + "\r\n\r\n";
    if (!connection->write(ask.data(), ask.size()))
    {
        *why = "the connection broke off";

        return nullptr;
    }

    return std::unique_ptr<DeskWire>(new DeskWire(host, std::move(connection), std::move(proof), link));
}

bool DeskWire::accepted()
{
    const std::size_t end = m_in.find("\r\n\r\n");

    if (end == std::string::npos)
    {
        return m_in.size() <= kMaxHead;
    }

    const std::string head = Text::lower(m_in.substr(0, end)) + "\r\n";

    m_in.erase(0, end + 4);
    m_accepted = head.compare(0, 13, "http/1.1 101 ") == 0 &&
                 head.find("\r\nx-updraft-link: " + m_link + "\r\n") != std::string::npos;

    return m_accepted;
}

// A client's frames are masked. That protects proxies from pages that choose what is sent; this is sealed already, so a
// mask that changes nothing does, and a slow computer has no second pass over each picture.
bool DeskWire::frame(Kind kind, std::string_view data)
{
    constexpr unsigned kMasked = 0x80;
    constexpr std::size_t kShort = 126;
    constexpr std::size_t kMiddle = 0x10000;
    std::string out;

    out.reserve(data.size() + 14);
    out += char(0x80 | unsigned(kind));

    if (data.size() < kShort)
    {
        out += char(kMasked | data.size());
    }
    else
    {
        const int bytes = data.size() < kMiddle ? 2 : 8;

        out += char(kMasked | (bytes == 2 ? 126U : 127U));

        for (int i = bytes; --i >= 0;)
        {
            out += char(std::uint64_t(data.size()) >> (8 * i));
        }
    }

    out.append(4, '\0');
    out += data;

    return m_server && m_server->write(out.data(), out.size());
}

bool DeskWire::send(std::string_view message)
{
    return frame(Kind::Binary, m_proof.message(message));
}

bool DeskWire::prove()
{
    const std::int64_t now = m_host.uptimeSeconds();

    if (now - m_proven > LineProof::kMissing / 1000)
    {
        return false;
    }

    if (!m_up || now - m_asked < LineProof::kEvery / 1000)
    {
        return true;
    }

    m_asked = now;
    return frame(Kind::Binary, m_proof.proof());
}

bool DeskWire::take(std::vector<std::string>* out)
{
    while (m_server && m_server->ready() == Stream::Ready::Yes)
    {
        char block[8 * 1024];
        const std::ptrdiff_t n = m_server->read(block, sizeof block);

        if (n <= 0)
        {
            return false;
        }

        m_in.append(block, std::size_t(n));

        if ((!m_accepted && !accepted()) || (m_accepted && !opened(out)))
        {
            return false;
        }
    }

    return m_server && prove();
}

bool DeskWire::opened(std::vector<std::string>* out)
{
    const auto at = [this](std::size_t i)
    {
        return static_cast<unsigned char>(m_in[i]);
    };

    while (m_in.size() >= 2)
    {
        const unsigned first = at(0);
        const unsigned size = at(1);
        const std::size_t more = size == 126 ? 2 : size == 127 ? 8 : 0;

        if (size > 127 || (first & 0x70) != 0) // a server's frames have no mask, and nothing was agreed on
        {
            return false;
        }

        if (m_in.size() < 2 + more)
        {
            return true;
        }

        std::uint64_t length = more == 0 ? size : 0;

        for (std::size_t i = 0; i < more; ++i)
        {
            length = length << 8 | at(2 + i);
        }

        if (length > kMost)
        {
            return false;
        }

        if (m_in.size() < 2 + more + length)
        {
            return true;
        }

        const std::string data = m_in.substr(2 + more, std::size_t(length));

        m_in.erase(0, 2 + more + std::size_t(length));

        if (!heard(Kind(first & 0x0F), (first & 0x80) != 0, data, out))
        {
            return false;
        }
    }

    return true;
}

bool DeskWire::heard(Kind kind, bool last, std::string_view data, std::vector<std::string>* out)
{
    if (kind == Kind::Ping)
    {
        return frame(Kind::Pong, data);
    }

    if (kind == Kind::Pong)
    {
        return true;
    }

    if ((kind != Kind::Binary && kind != Kind::More) || m_part.size() + data.size() > kMost)
    {
        return false;
    }

    m_part += data;

    if (!last)
    {
        return true;
    }

    const std::string whole = std::exchange(m_part, {});
    switch (m_proof.take(whole))
    {
    case LineProof::Got::Message:
        out->emplace_back(LineProof::within(whole));
        return true;
    case LineProof::Got::Proof:
        m_proven = m_host.uptimeSeconds();
        m_up = true;
        return true;
    case LineProof::Got::Wrong:
        break;
    }

    return false;
}

void DeskWire::close()
{
    frame(Kind::Close, {});
    m_server.reset();
}

} // namespace updraft::legacy
