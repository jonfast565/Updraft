#include "updraft/lite/Download.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <cstring>

namespace updraft::lite {

using base::Text;

std::unique_ptr<Stream> Download::open(Host &host, const Address &file, std::string *why)
{
    std::string reason;
    if (file.web() && host.secure()) return fetched(host, file, why);
    const auto proxy = file.web() ? host.proxyFor(file.server()) : std::nullopt;
    auto server = proxy ? host.connect(proxy->server, proxy->port, &reason) : host.connect(file.server(), file.port(), &reason);
    if (!server) { *why = "Cannot reach " + (proxy ? "the proxy " + proxy->server : file.server()) + (reason.empty() ? "" : ": " + reason); return nullptr; }
    std::unique_ptr<Download> d(new Download(host, std::move(server)));
    if (file.web() ? d->startHttp(file, proxy, &reason) : d->startGopher(file, &reason)) return d;
    *why = file.server() + ": " + reason + " (" + file.path() + ")";
    return nullptr;
}

// By the system itself. How long it may take and how much must arrive is still checked here.
std::unique_ptr<Stream> Download::fetched(Host &host, const Address &file, std::string *why)
{
    std::string reason;
    std::int64_t length = -1;
    host.working({});
    auto answer = host.fetch(file, host.ownProxy(), &length, &reason);
    if (!answer) { *why = file.server() + ": " + reason + " (" + file.path() + ")"; return nullptr; }
    std::unique_ptr<Download> d(new Download(host, std::move(answer)));
    d->m_left = length;
    return d;
}

// HTTP/1.0: the answer comes in one piece, and the connection ends with it.
bool Download::startHttp(const Address &file, const std::optional<Proxy> &proxy, std::string *why)
{
    const std::string host = file.server() + (file.port() == 80 ? "" : ":" + std::to_string(file.port()));
    const std::string path = file.path().empty() ? "/" : file.path(), login = proxy ? proxy->authorization() : std::string();
    const std::string ask = "GET " + (proxy ? "http://" + host : std::string()) + path + " HTTP/1.0\r\nHost: " + host + "\r\nUser-Agent: Updraft\r\n"
                            + (login.empty() ? "" : "Proxy-Authorization: " + login + "\r\n") + "Connection: close\r\n\r\n";
    if (!m_server->write(ask.data(), ask.size())) { *why = "the connection broke off"; return false; }
    std::size_t end;
    while ((end = m_waiting.find("\r\n\r\n")) == std::string::npos) {
        if (m_waiting.size() > kMaxHead) { *why = "not an answer this client understands"; return false; }
        if (receive() <= 0) { *why = m_waiting.empty() ? "no answer" : "the connection broke off"; return false; }
    }
    const auto size = length(std::string_view(m_waiting).substr(0, end), why);
    if (!size) return false;
    m_left = *size;
    m_waiting.erase(0, end + 4);
    return true;
}

bool Download::startGopher(const Address &file, std::string *why)
{
    const std::string ask = file.path() + "\r\n";
    if (!m_server->write(ask.data(), ask.size())) { *why = "the connection broke off"; return false; }
    constexpr std::size_t kLongestError = 1024;
    std::ptrdiff_t n = 1;
    while (m_waiting.size() < kLongestError && (n = receive()) > 0) {}
    if (n < 0 || (n == 0 && m_waiting.empty())) { *why = "no answer"; return false; }
    m_ended = n == 0;
    if (!m_ended || !gopherError(m_waiting)) return true;
    *why = "it does not have that file";
    return false;
}

bool Download::gopherError(std::string_view answer)
{
    const std::string_view line = answer.substr(0, answer.find('\n'));
    return !line.empty() && line.front() == '3' && std::count(line.begin(), line.end(), '\t') >= 3;
}

std::optional<std::int64_t> Download::length(std::string_view head, std::string *why)
{
    const auto fail = [why](std::string m) { *why = std::move(m); return std::nullopt; };
    const std::vector<std::string> lines = Text::split(head, '\n');
    const std::string status = Text::trimmed(lines[0]);
    if (status.size() < 12 || status.compare(0, 7, "HTTP/1.") != 0 || status[8] != ' ') return fail("not an answer this client understands");
    const std::string code = status.substr(9, 3);
    if (code == "404") return fail("it does not have that file");
    if (code == "407") return fail("the proxy asks for a name and password: set proxy to http://name:password@server:port in config.jsn");
    if (code[0] == '3') return fail("it sends the client elsewhere (" + code + "): put the final address in source.url");
    if (code != "200" || (status.size() > 12 && status[12] != ' ')) return fail("it answered " + code);
    std::int64_t length = -1;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::size_t colon = lines[i].find(':');
        if (colon == std::string::npos) return fail("not an answer this client understands");
        const std::string name = Text::lower(lines[i].substr(0, colon)), value = Text::trimmed(lines[i].substr(colon + 1));
        if (name == "transfer-encoding" || (name == "content-encoding" && Text::lower(value) != "identity")) return fail("it packs its answers, which this client cannot read");
        if (name != "content-length") continue;
        const bool number = !value.empty() && value.size() <= 15 && std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (!number || length >= 0) return fail("not an answer this client understands");
        length = std::strtoll(value.c_str(), nullptr, 10);
    }
    return length;
}

// Slower than the slowest modem on average is a server that only keeps this client busy.
bool Download::tooSlow() const
{
    constexpr std::int64_t kGrace = 60, kLeastPerSecond = 100;
    const std::int64_t seconds = m_host.uptimeSeconds() - m_started;
    return seconds > kGrace && m_received < (seconds - kGrace) * kLeastPerSecond;
}

std::ptrdiff_t Download::receive()
{
    char block[8 * 1024];
    m_host.working({});
    const std::ptrdiff_t n = tooSlow() ? -1 : m_server->read(block, sizeof block);
    if (n <= 0) return n;
    m_received += n;
    m_waiting.append(block, std::size_t(n));
    return n;
}

std::ptrdiff_t Download::read(char *to, std::size_t max)
{
    if (m_left == 0) return 0;
    if (m_waiting.empty() && !m_ended) {
        const std::ptrdiff_t n = receive();
        if (n < 0) return -1;
        m_ended = n == 0;
    }
    if (m_waiting.empty()) return m_left > 0 ? -1 : 0;   // less than was promised is an error, not an end
    std::size_t n = std::min(max, m_waiting.size());
    if (m_left > 0) n = std::size_t(std::min<std::int64_t>(std::int64_t(n), m_left));
    std::memcpy(to, m_waiting.data(), n);
    m_waiting.erase(0, n);
    if (m_left > 0) m_left -= std::int64_t(n);
    return std::ptrdiff_t(n);
}

} // namespace updraft::lite
