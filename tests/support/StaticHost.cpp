#include "StaticHost.h"

#include "File.h"
#include "FileInfo.h"
#include "updraft/base/Crypto.h"

#include <chrono>
#include <regex>
#include <thread>

namespace updraft::test
{

StaticHost::StaticHost(std::string root)
    : m_root(std::move(root)),
      m_server(std::make_unique<TestHttpServer>(
          [this](const Conn& c, const TestHttpServer::Request& r)
          {
              handle(c, r);
          }))
{}

StaticHost::~StaticHost()
{
    m_server.reset(); // first: its thread uses the rest
}

bool StaticHost::start()
{
    return m_server->start();
}

Url StaticHost::baseUrl() const
{
    return Url(m_server->baseUrl());
}

std::vector<StaticHost::Recorded> StaticHost::requests() const
{
    std::lock_guard lock(m_mutex);

    return m_requests;
}

std::vector<StaticHost::Recorded> StaticHost::requestsMatching(std::string_view part) const
{
    std::vector<Recorded> list;

    for (const Recorded& x : requests())
    {
        if (x.target.find(part) != std::string::npos)
        {
            list.push_back(x);
        }
    }

    return list;
}

void StaticHost::reply(const Conn& c, int status, std::string_view body,
                       const std::vector<std::pair<std::string, std::string>>& headers, bool head)
{
    std::string out = TestHttpServer::statusLine(status);

    for (const auto& [k, v] : headers)
    {
        out += k + ": " + v + "\r\n";
    }

    out += "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n";

    if (!head)
    {
        out += body;
    }

    c->write(out);
    c->close();
}

void StaticHost::handle(Conn c, const TestHttpServer::Request& r)
{
    const Recorded req
    {
        r.method,
        r.target,
        { r.headers.begin(), r.headers.end() }
    };

    {
        std::lock_guard lock(m_mutex);

        m_requests.push_back(req);
    }

    for (int waited = 0; hold && waited < 1000; ++waited)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    if (failNext > 0)
    {
        --failNext;
        reply(c, 503, "try later");
        return;
    }

    if (req.method != "GET" && req.method != "HEAD")
    {
        reply(c, 405, {});
        return;
    }

    const std::string path = Url::fromPercentEncoding(req.target.substr(0, req.target.find('?')));

    if (!redirectSuffix.empty() && redirectTo.isValid() && req.target.ends_with(redirectSuffix))
    {
        reply(c, 302, {}, { { "Location", redirectTo.resolved(Url(req.target.substr(1))).toEncoded() } });
        return;
    }

    if (path.find("..") != std::string::npos || !path.starts_with('/'))
    {
        reply(c, 400, {});
        return;
    }

    const std::string file = m_root + path;

    if (!FileInfo(file).isFile())
    {
        reply(c, 404, "not found");
        return;
    }

    File otherFile(file);

    if (!otherFile.open(File::ReadOnly))
    {
        reply(c, 404, "not found");
        return;
    }

    const std::string data = otherFile.readAll();
    const std::string etag = '"' + base::Crypto::sha256Hex(data).substr(0, 20) + '"';

    const auto inm = req.headers.find("if-none-match");
    if (inm != req.headers.end() && inm->second == etag)
    {
        reply(c, 304, {}, { { "ETag", etag } });
        return;
    }

    static const std::regex range(R"(^bytes=(\d+)-$)");
    std::smatch match;
    const auto rh = req.headers.find("range");
    const bool head = req.method == "HEAD";

    if (rh != req.headers.end() && std::regex_match(rh->second, match, range))
    {
        const auto from = std::stoll(match[1]);
        const auto size = std::int64_t(data.size());

        if (from >= size)
        {
            reply(c, 416, {}, { { "Content-Range", "bytes */" + std::to_string(size) } }, head);
            return;
        }

        const std::string contentRange =
            "bytes " + std::to_string(from) + '-' + std::to_string(size - 1) + '/' + std::to_string(size);
        const std::string_view rest = std::string_view(data).substr(std::size_t(from));

        if (stall(c, 206, rest, "ETag: " + etag + "\r\nContent-Range: " + contentRange + "\r\n", head))
        {
            return;
        }

        reply(c, 206, rest, { { "ETag", etag }, { "Content-Range", contentRange } }, head);
        return;
    }

    if (stall(c, 200, data, "ETag: " + etag + "\r\nAccept-Ranges: bytes\r\n", head))
    {
        return;
    }

    reply(c, 200, data, { { "ETag", etag }, { "Accept-Ranges", "bytes" } }, head);
}

// stallAfter: the headers and that many bytes of the body go out, then nothing for 30 s (a link that went quiet).
bool StaticHost::stall(const Conn& c, int status, std::string_view body, const std::string& headers, bool head)
{
    const std::size_t n = stallAfter;

    if (n == 0 || head || n >= body.size())
    {
        return false;
    }

    c->write(TestHttpServer::statusLine(status) + headers + "Content-Length: " + std::to_string(body.size()) +
             "\r\nConnection: close\r\n\r\n" + std::string(body.substr(0, n)));

    auto sendRest = [weak = std::weak_ptr<TestHttpServer::Connection>(c), rest = std::string(body.substr(n))]
    {
        if (const auto conn = weak.lock())
        {
            conn->write(rest);
            conn->close();
        }
    };

    c->after(std::chrono::seconds(30), std::move(sendRest));
    return true;
}

} // namespace updraft::test
