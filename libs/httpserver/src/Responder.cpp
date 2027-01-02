#include "updraft/httpserver/Responder.h"

#include "updraft/base/Text.h"
#include "updraft/httpserver/ByteRange.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/Stream.h"
#include "updraft/httpserver/WebSocket.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>

namespace updraft::http
{

Responder::Responder(std::shared_ptr<Connection> c)
    : m_c(std::move(c))
{}

Responder::~Responder() = default;

bool Responder::connected() const
{
    return !m_answered && m_c->open();
}

void Responder::send(int status, std::string_view body, const Headers& headers)
{
    if (!m_c->open() || m_answered.exchange(true))
    {
        return;
    }

    std::string out = "HTTP/1.1 " + std::to_string(status) + ' ' + HttpServer::reasonPhrase(status) + "\r\n";

    for (const auto& [k, v] : headers)
    {
        out += k + ": " + v + "\r\n";
    }

    out += lengthAndEnd(body.size());
    out += body;
    m_c->write(std::move(out));
}

std::string Responder::lengthAndEnd(std::uint64_t length) const
{
    return "Content-Length: " + std::to_string(length) + "\r\nConnection: " + (m_c->stays() ? "keep-alive" : "close") +
           "\r\n\r\n";
}

void Responder::Connection::writeStreamed(std::string head, Body body)
{
    std::string all = std::move(head);

    char buf[256 * 1024];
    for (std::uint64_t left = body.length; left > 0;)
    {
        const long n = body.read(buf, std::size_t(std::min<std::uint64_t>(left, sizeof buf)));

        if (n <= 0)
        {
            return abort();
        }

        all.append(buf, std::size_t(n));
        left -= std::uint64_t(n);
    }

    write(std::move(all));
}

void Responder::sendFile(const std::string& path, const Request& request, Headers headers, std::shared_ptr<void> held)
{
    std::error_code ec;
    const bool regular = std::filesystem::is_regular_file(path, ec);
    const std::uint64_t size = regular ? std::filesystem::file_size(path, ec) : 0;
    auto file = std::make_shared<std::ifstream>(path, std::ios::binary);

    if (!regular || ec || !*file)
    {
        return send(404, "not found\n");
    }

    ByteRange range;
    const auto kind = ByteRange::parse(request.header("range"), size, &range);

    if (kind == ByteRange::Kind::Unsatisfiable)
    {
        return send(416, "", { { "Content-Range", "bytes */" + std::to_string(size) } });
    }

    if (!m_c->open() || m_answered.exchange(true))
    {
        return;
    }

    const int status = kind == ByteRange::Kind::Part ? 206 : 200;
    std::string head = "HTTP/1.1 " + std::to_string(status) + ' ' + HttpServer::reasonPhrase(status) + "\r\n";

    headers.insert(headers.begin(), { "Accept-Ranges", "bytes" });

    if (kind == ByteRange::Kind::Part)
    {
        headers.emplace_back("Content-Range", "bytes " + std::to_string(range.first) + '-' +
                                                  std::to_string(range.first + range.length - 1) + '/' +
                                                  std::to_string(size));
    }

    for (const auto& [k, v] : headers)
    {
        head += k + ": " + v + "\r\n";
    }

    head += lengthAndEnd(range.length);

    if (request.method == "HEAD")
    {
        return m_c->write(std::move(head));
    }

    file->seekg(std::streamoff(range.first));

    const auto read = [file, held = std::move(held)](char* buf, std::size_t n) -> long
    {
        file->read(buf, std::streamsize(n));
        return long(file->gcount());
    };

    m_c->writeStreamed(std::move(head), { read, range.length });
}

void Responder::sendJson(int status, const base::Json& body, Headers headers)
{
    headers.insert(headers.begin(), { "Content-Type", "application/json" });
    send(status, body.dump(), headers);
}

std::shared_ptr<Stream> Responder::stream(int status, const Headers& headers)
{
    if (!m_c->open() || m_answered)
    {
        return nullptr;
    }

    std::string head = "HTTP/1.1 " + std::to_string(status) + ' ' + HttpServer::reasonPhrase(status) + "\r\n";

    for (const auto& [k, v] : headers)
    {
        head += k + ": " + v + "\r\n";
    }

    auto result = m_c->stream(head + "Connection: close\r\n\r\n"); // it ends with the connection

    if (result)
    {
        m_answered = true;
    }

    return result;
}

std::shared_ptr<WebSocket> Responder::upgrade(const Request& request, WebSocket::Options options,
                                              WebSocket::Events events)
{
    if (!m_c->open() || m_answered || !isUpgrade(request))
    {
        return nullptr;
    }

    auto upgrade = m_c->upgrade(request, options, std::move(events));

    if (upgrade)
    {
        m_answered = true;
    }

    return upgrade;
}

bool Responder::isUpgrade(const Request& r)
{
    return r.method == "GET" && base::Text::lower(r.header("upgrade")) == "websocket" &&
           !r.header("sec-websocket-key").empty();
}

void Responder::abort()
{
    m_answered = true;
    m_c->abort();
}

} // namespace updraft::http
