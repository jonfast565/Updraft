#include "updraft/legacy/KeptLine.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Download.h"
#include "updraft/legacy/Files.h"

namespace updraft::legacy
{

using base::Text;

bool KeptLine::stillOpen(const Address& to) const
{
    // Nothing was asked, so what there is to read can only be the end.
    return m_server && m_place == to.text() && m_host.uptimeSeconds() - m_used < kUnused &&
           m_server->ready() != Stream::Ready::Yes;
}

std::optional<std::string> KeptLine::post(const Address& server, const std::string& body, std::size_t most,
                                          std::string* why)
{
    const Address to = m_host.wayTo(server); // it may have moved

    if (to.kind() == Address::Kind::Http && m_host.proxyFor(to.server()))
    {
        const auto in = Download::open(m_host, to, why, &body);

        return in ? Files::read(*in, to.text(), most, why) : std::nullopt;
    }

    for (const bool again : { stillOpen(to), false })
    {
        if (!again)
        {
            m_server.reset(); // the system may have only one
            m_server = Download::connected(m_host, to, why);
            m_place = to.text();
        }

        if (!m_server)
        {
            return std::nullopt;
        }

        std::string answer;
        const Told told = ask(to, body, most, &answer, why);

        if (told == Told::Answer)
        {
            return answer;
        }

        m_server.reset();

        if (told == Told::Failure || !again)
        {
            break;
        }
    }

    *why = to.server() + ": " + *why + " (" + to.path() + ")";

    return std::nullopt;
}

KeptLine::Told KeptLine::ask(const Address& to, const std::string& body, std::size_t most, std::string* answer,
                             std::string* why)
{
    const std::string port = to.port() == to.usualPort() ? "" : ":" + std::to_string(to.port());
    const std::string text = "POST " + to.path() + " HTTP/1.0\r\nHost: " + to.server() + port +
                             "\r\nUser-Agent: Updraft\r\nConnection: keep-alive\r\nContent-Type: application/json\r\n" +
                             "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    *why = "the connection broke off";

    if (!m_server->write(text.data(), text.size()))
    {
        return Told::Silence;
    }

    std::string in;
    std::size_t head = std::string::npos;
    std::optional<std::int64_t> length;

    while (!length || *length < 0 || std::int64_t(in.size()) < *length)
    {
        char block[8 * 1024];

        m_host.working({});

        const std::ptrdiff_t n = m_server->read(block, sizeof block);

        if (n == 0 && length && *length < 0)
        {
            break; // it did not say how long it is, and ends with the connection
        }

        if (n <= 0)
        {
            return in.empty() && !length && n == 0 ? Told::Silence : Told::Failure;
        }

        in.append(block, std::size_t(n));

        if (!length && (head = in.find("\r\n\r\n")) != std::string::npos)
        {
            length = Download::length(std::string_view(in).substr(0, head), why);

            if (!length)
            {
                return Told::Failure;
            }

            *why = "the connection broke off";

            const std::string lines = Text::lower(in.substr(0, head)) + "\r\n";
            if (lines.find("\r\nconnection: keep-alive\r\n") == std::string::npos)
            {
                m_place.clear(); // not for another one
            }

            in.erase(0, head + 4);
        }

        if (in.size() > most + (length ? 0 : Download::kMaxHead) || (!length && in.size() > Download::kMaxHead) ||
            (length && *length > std::int64_t(most)))
        {
            *why = "the answer is too long";

            return Told::Failure;
        }
    }

    if (*length >= 0 && in.size() != std::size_t(*length))
    {
        *why = "not an answer this client understands";

        return Told::Failure;
    }

    m_used = m_host.uptimeSeconds();

    *answer = std::move(in);

    return Told::Answer;
}

} // namespace updraft::legacy
