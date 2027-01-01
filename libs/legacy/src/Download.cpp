#include "updraft/legacy/Download.h"

#include "updraft/legacy/WebAccess.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace updraft::legacy
{

using base::Text;

// Never from https to anything less, and only to the servers the address may go to.
std::unique_ptr<Stream> Download::open(Host& host, const Address& file, std::string* why, const std::string* body)
{
    Address at = host.wayTo(file);
    for (int hop = 0;; ++hop)
    {
        std::string elsewhere;

        if (auto answer = ask(host, at, body, &elsewhere, why))
        {
            return answer;
        }

        if (elsewhere.empty() || body)
        {
            return nullptr;
        }

        if (hop == kMostHops)
        {
            *why = file.server() + ": it redirects too many times";

            return nullptr;
        }

        std::string reason;
        const auto next = at.redirected(elsewhere, &reason);

        if (!next)
        {
            *why = at.server() + ": its redirect was refused: " + reason;

            return nullptr;
        }

        at = *next;
    }
}

// The system's own https first: it knows its proxies and authorities. It may be too old for this server.
std::unique_ptr<Stream> Download::ask(Host& host, const Address& file, const std::string* body, std::string* elsewhere,
                                      std::string* why)
{
    const bool https = file.kind() == Address::Kind::Https;

    const bool found = file.web() && host.wayIs(file); // the system's own would ask its proxy
    if (file.web() && host.web() && !body && !found)
    {
        auto currentFetched = fetched(host, file, elsewhere, why);
        if (currentFetched || !elsewhere->empty() || !https || !host.securesItself())
        {
            return currentFetched;
        }
    }

    std::string reason;
    auto server = connected(host, file, &reason);

    if (!server)
    {
        *why = reason;

        return nullptr;
    }

    std::unique_ptr<Download> download(new Download(host, std::move(server)));
    const auto proxy =
        file.web() && !https ? host.proxyFor(file.server()) : std::nullopt; // https went through it already
    if (file.web() ? download->startHttp(file, proxy, body, elsewhere, &reason) : download->startGopher(file, &reason))
    {
        return download;
    }

    *why = file.server() + ": " + reason + " (" + file.path() + ")";

    return nullptr;
}

std::unique_ptr<Stream> Download::connected(Host& host, const Address& file, std::string* why)
{
    std::string reason;
    const bool https = file.kind() == Address::Kind::Https;
    const auto proxy = file.web() ? host.proxyFor(file.server()) : std::nullopt;

    host.working({});

    auto connect =
        proxy ? host.connect(proxy->server, proxy->port, &reason) : host.connect(file.server(), file.port(), &reason);

    if (!connect)
    {
        *why = "Cannot reach " + (proxy ? "the proxy " + proxy->server : file.server()) +
               (reason.empty() ? "" : ": " + reason);

        return nullptr;
    }

    if (https && proxy && !tunnel(host, *connect, file, *proxy, &reason))
    {
        *why = "The proxy " + proxy->server + ": " + reason;

        return nullptr;
    }

    if (https && !(connect = host.secured(std::move(connect), file.server(), &reason)))
    {
        *why = file.server() + ": " + reason;
    }

    return connect;
}

// Asks a proxy to pass everything on as it is. It learns the server's name, not what is said there.
bool Download::tunnel(Host& host, Stream& proxy, const Address& file, const Proxy& p, std::string* why)
{
    const std::string to = file.server() + ":" + std::to_string(file.port());
    const std::string login = p.authorization();
    const std::string ask = "CONNECT " + to + " HTTP/1.0\r\nHost: " + to + "\r\n" +
                            (login.empty() ? "" : "Proxy-Authorization: " + login + "\r\n") + "\r\n";
    std::string head;
    char c = 0;

    if (!proxy.write(ask.data(), ask.size()))
    {
        *why = "the connection broke off";

        return false;
    }

    while (head.size() < 4 || head.compare(head.size() - 4, 4, "\r\n\r\n") != 0)
    {
        // byte by byte: what follows belongs to the server
        host.working({});

        if (head.size() >= kMaxHead || proxy.read(&c, 1) != 1)
        {
            *why = "not an answer this client understands";

            return false;
        }

        head += c;
    }

    const std::string code = head.compare(0, 7, "HTTP/1.") == 0 && head.size() > 12 ? head.substr(9, 3) : std::string();

    if (code == "200")
    {
        return true;
    }

    *why = code == "407" ? "it asks for a name and password: Settings, Network, Proxy"
                         : "it does not let this computer through (" + code + ")";

    return false;
}

// By the system itself. How long it may take and how much must arrive is still checked here.
std::unique_ptr<Stream> Download::fetched(Host& host, const Address& file, std::string* elsewhere, std::string* why)
{
    std::string reason;
    WebAccess::Answer answer;

    host.working({});

    auto result = host.web()->fetch(file, host.ownProxy(), &answer, &reason);

    if (!result)
    {
        *elsewhere = answer.elsewhere;
        *why = file.server() + ": " + reason + " (" + file.path() + ")";

        return nullptr;
    }

    std::unique_ptr<Download> download(new Download(host, std::move(result)));
    download->m_left = answer.length;

    return download;
}

std::string Download::locationOf(std::string_view head)
{
    const std::vector<std::string> lines = Text::split(head, '\n');

    if (lines[0].size() < 12 || lines[0].compare(0, 7, "HTTP/1.") != 0 || lines[0][9] != '3')
    {
        return {};
    }

    for (const std::string& line : lines)
    {
        if (Text::lower(line.substr(0, 9)) == "location:")
        {
            return Text::trimmed(line.substr(9));
        }
    }

    return {};
}

// HTTP/1.0: the answer comes in one piece, and the connection ends with it.
bool Download::startHttp(const Address& file, const std::optional<Proxy>& proxy, const std::string* body,
                         std::string* elsewhere, std::string* why)
{
    const std::string host = file.server() + (file.port() == file.usualPort() ? "" : ":" + std::to_string(file.port()));
    const std::string path = file.path().empty() ? "/" : file.path();
    const std::string login = proxy ? proxy->authorization() : std::string();
    const std::string about =
        body ? "Content-Type: application/json\r\nContent-Length: " + std::to_string(body->size()) + "\r\n"
             : std::string();
    const std::string ask = (body ? "POST " : "GET ") + (proxy ? "http://" + host : std::string()) + path +
                            " HTTP/1.0\r\nHost: " + host + "\r\nUser-Agent: Updraft\r\n" +
                            (login.empty() ? "" : "Proxy-Authorization: " + login + "\r\n") + "Connection: close\r\n" +
                            about + "\r\n" + (body ? *body : std::string());
    if (!m_server->write(ask.data(), ask.size()))
    {
        *why = "the connection broke off";

        return false;
    }

    std::size_t end;

    while ((end = m_waiting.find("\r\n\r\n")) == std::string::npos)
    {
        if (m_waiting.size() > kMaxHead)
        {
            *why = "not an answer this client understands";

            return false;
        }

        if (receive() <= 0)
        {
            *why = m_waiting.empty() ? "no answer" : "the connection broke off";

            return false;
        }
    }

    *elsewhere = locationOf(std::string_view(m_waiting).substr(0, end));
    const auto size = length(std::string_view(m_waiting).substr(0, end), why);

    if (!size)
    {
        return false;
    }

    m_left = *size;
    m_waiting.erase(0, end + 4);
    return true;
}

bool Download::startGopher(const Address& file, std::string* why)
{
    const std::string ask = file.path() + "\r\n";
    if (!m_server->write(ask.data(), ask.size()))
    {
        *why = "the connection broke off";

        return false;
    }

    constexpr std::size_t kLongestError = 1024;
    std::ptrdiff_t n = 1;

    while (m_waiting.size() < kLongestError && (n = receive()) > 0)
    {
    }

    if (n < 0 || (n == 0 && m_waiting.empty()))
    {
        *why = "no answer";

        return false;
    }

    m_ended = n == 0;

    if (!m_ended || !gopherError(m_waiting))
    {
        return true;
    }

    *why = std::string(kMissing);

    return false;
}

bool Download::gopherError(std::string_view answer)
{
    const std::string_view line = answer.substr(0, answer.find('\n'));

    return !line.empty() && line.front() == '3' && std::count(line.begin(), line.end(), '\t') >= 3;
}

std::optional<std::int64_t> Download::length(std::string_view head, std::string* why)
{
    const auto fail = [why](std::string m)
    {
        *why = std::move(m);

        return std::nullopt;
    };

    const std::vector<std::string> lines = Text::split(head, '\n');
    const std::string status = Text::trimmed(lines[0]);

    if (status.size() < 12 || status.compare(0, 7, "HTTP/1.") != 0 || status[8] != ' ')
    {
        return fail("not an answer this client understands");
    }

    const std::string code = status.substr(9, 3);

    if (code == "404")
    {
        return fail(std::string(kMissing));
    }

    if (code == "407")
    {
        return fail("the proxy asks for a name and password: Settings, Network, Proxy");
    }

    if (code[0] == '3')
    {
        return fail("it sends the client elsewhere (" + code + "): put the final address in source.url");
    }

    if (code != "200" || (status.size() > 12 && status[12] != ' '))
    {
        return fail("it answered " + code);
    }

    std::int64_t length = -1;

    for (std::size_t i = 1; i < lines.size(); ++i)
    {
        const std::size_t colon = lines[i].find(':');

        if (colon == std::string::npos)
        {
            return fail("not an answer this client understands");
        }

        const std::string name = Text::lower(lines[i].substr(0, colon));
        const std::string value = Text::trimmed(lines[i].substr(colon + 1));

        if (name == "transfer-encoding" || (name == "content-encoding" && Text::lower(value) != "identity"))
        {
            return fail("it packs its answers, which this client cannot read");
        }

        if (name != "content-length")
        {
            continue;
        }

        const auto matches = [](char c)
        {
            return c >= '0' && c <= '9';
        };

        const bool number = !value.empty() && value.size() <= 15 && std::all_of(value.begin(), value.end(), matches);
        if (!number || length >= 0)
        {
            return fail("not an answer this client understands");
        }

        length = std::strtoll(value.c_str(), nullptr, 10);
    }

    return length;
}

// Slower than the slowest modem on average is a server that only keeps this client busy.
bool Download::tooSlow() const
{
    constexpr std::int64_t kGrace = 60;
    constexpr std::int64_t kLeastPerSecond = 100;
    const std::int64_t seconds = m_host.uptimeSeconds() - m_started;

    return seconds > kGrace && m_received < (seconds - kGrace) * kLeastPerSecond;
}

std::ptrdiff_t Download::receive()
{
    char block[8 * 1024];

    m_host.working({});

    const std::ptrdiff_t n = tooSlow() ? -1 : m_server->read(block, sizeof block);

    if (n <= 0)
    {
        return n;
    }

    m_received += n;
    m_waiting.append(block, std::size_t(n));
    return n;
}

std::ptrdiff_t Download::read(char* to, std::size_t max)
{
    if (m_left == 0)
    {
        return 0;
    }

    if (m_waiting.empty() && !m_ended)
    {
        const std::ptrdiff_t n = receive();

        if (n < 0)
        {
            return -1;
        }

        m_ended = n == 0;
    }

    if (m_waiting.empty())
    {
        return m_left > 0 ? -1 : 0; // less than was promised is an error, not an end
    }

    std::size_t n = std::min(max, m_waiting.size());

    if (m_left > 0)
    {
        n = std::size_t(std::min<std::int64_t>(std::int64_t(n), m_left));
    }

    std::memcpy(to, m_waiting.data(), n);
    m_waiting.erase(0, n);

    if (m_left > 0)
    {
        m_left -= std::int64_t(n);
    }

    return std::ptrdiff_t(n);
}

} // namespace updraft::legacy
