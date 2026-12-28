// +--------------------------------------------------------------------------------------------------+
// | File:        LyingServer.h                                                                       |
// | Description: Stands before a real fleet server and changes its answers, as whoever has taken it  |
// |              would.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// In front of a real fleet server: passes every request on and changes what comes back, as somebody would who has taken
// the server. Without a lie it is as honest as the one behind it, so a case shows both: the true answer counts, the
// changed one doesn't.
#include "Compare.h"
#include "Current.h"
#include "Fetch.h"
#include "Main.h"
#include "Rows.h"
#include "Skip.h"
#include "Suite.h"
#include "Teardowns.h"
#include "Test.h"
#include "TestHttpServer.h"
#include "updraft/base/Json.h"
#include "Wait.h"

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace updraft::test
{

class LyingServer
{
public:
    using Json = base::Json;

    explicit LyingServer(std::string behind)
        : m_behind(std::move(behind)),
          m_server(
              [this](const auto& c, const auto& r)
              {
                  answer(c, r);
              })
    {
        while (m_behind.ends_with('/'))
        {
            m_behind.pop_back();
        }

        REQUIRE(m_server.start());
    }

    std::string base() const
    {
        const std::string url = m_server.baseUrl();

        return url.substr(0, url.size() - 1);
    }

    // From now on, what it answers to `method path` (without the query) goes through `change`; an empty function: the
    // truth again.
    void about(const std::string& path, std::function<void(Json&)> change, const std::string& method = "GET")
    {
        rewrite(path, parsed(std::move(change)), method);
    }

    void rewrite(const std::string& path, std::function<void(std::string&)> change, const std::string& method = "GET")
    {
        std::lock_guard lock(m_server.mutex());

        if (change)
        {
            m_lies[method + " " + path] = std::move(change);
        }
        else
        {
            m_lies.erase(method + " " + path);
        }
    }

    void honest()
    {
        std::lock_guard lock(m_server.mutex());

        m_lies.clear();
    }

    // How often it was asked: a case whose lie nobody heard shows nothing.
    int asked(const std::string& path, const std::string& method = "GET")
    {
        std::lock_guard lock(m_server.mutex());

        return m_asked[method + " " + path];
    }

private:
    static std::function<void(std::string&)> parsed(std::function<void(Json&)> change)
    {
        if (!change)
        {
            return {};
        }

        return [change = std::move(change)](std::string& body)
        {
            if (auto currentParsed = Json::parse(body))
            {
                change(*currentParsed);
                body = currentParsed->dump();
            }
        };
    }

    void answer(const std::shared_ptr<TestHttpServer::Connection>& c, const TestHttpServer::Request& r)
    {
        const std::string path = r.target.substr(0, r.target.find('?'));
        const std::string what = r.method + " " + path;

        ++m_asked[what];

        Fetch::Answer currentAnswer;
        currentAnswer.status =
            404; // no live channel: a stream would keep everybody else waiting, and clients do without

        if (path.find("/live") == std::string::npos)
        {
            currentAnswer = pass(r);
        }

        if (const auto lie = m_lies.find(what); lie != m_lies.end())
        {
            lie->second(currentAnswer.body);
        }

        c->write(TestHttpServer::statusLine(currentAnswer.status ? currentAnswer.status : 502) +
                 "Content-Type: application/json\r\nContent-Length: " + std::to_string(currentAnswer.body.size()) +
                 "\r\nConnection: close\r\n\r\n");

        if (r.method != "HEAD")
        {
            c->write(currentAnswer.body);
        }

        c->close();
    }

    Fetch::Answer pass(const TestHttpServer::Request& r) const
    {
        io::HttpRequest on;
        on.method = r.method;
        on.url = m_behind + r.target;
        on.body = r.body;

        for (const auto& [name, value] : r.headers)
        {
            if (name != "host" && name != "content-length" && name != "connection" && name != "accept-encoding" &&
                name != "transfer-encoding" && name != "expect")
            {
                on.setHeader(name, value);
            }
        }

        return Fetch::run(std::move(on));
    }

    std::string m_behind;
    std::map<std::string, std::function<void(std::string&)>> m_lies;
    std::map<std::string, int> m_asked;
    TestHttpServer m_server;
};

} // namespace updraft::test
