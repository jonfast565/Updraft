#include "FakeServer.h"

#include "FakeMachine.h"
#include "updraft/base/Url.h"
#include "updraft/legacy/Release.h"

#include <cstring>

using namespace updraft;

void FakeServer::serve(test::FakeMachine& m)
{
    m.onConnect = [this, &m](const std::string& server, int port, std::string* why) -> std::unique_ptr<legacy::Stream>
    {
        last = server + ":" + std::to_string(port);

        if (unreachable)
        {
            *why = "nobody answers";

            return nullptr;
        }

        return std::make_unique<Connection>(*this, m);
    };
}

std::string FakeServer::answer(const std::string& request) const
{
    const bool http = request.compare(0, 4, "GET ") == 0;
    const std::string path = http ? request.substr(4, request.find(' ', 4) - 4) : request.substr(0, request.find('\r'));

    if (request.compare(0, 8, "CONNECT ") == 0)
    {
        return "HTTP/1.0 200 Connection established\r\n\r\n";
    }

    const auto bytes = path.compare(0, 8, "/updates") == 0
                           ? base::Fs::readFile(m_root + base::Url::percentDecode(path.substr(8)), 1 << 24)
                           : std::nullopt;

    if (!http)
    {
        return bytes ? *bytes : "3Not here\t\terror.host\t1\r\n.\r\n";
    }

    if (!bytes)
    {
        return "HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\n\r\ngone";
    }

    return "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
           std::to_string(bytes->size()) + "\r\n\r\n" + *bytes;
}
