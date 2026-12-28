// +--------------------------------------------------------------------------------------------------+
// | File:        Liar.h                                                                              |
// | Description: Answers every report with whatever the test says, whatever the agent has already    |
// |              taken or refused.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TestHttpServer.h"
#include "TwoPeopleMachine.h"

#include <mutex>
#include <string>
#include <vector>

// Answers every report with whatever the test says, whatever the agent has already taken or refused.
struct Liar : TwoPeopleMachine
{
    std::string commands = "[]"; // under server.mutex()
    base::Json trust;            // a trust file that goes with them
    std::vector<std::string> bodies;
    test::TestHttpServer server
    {
        [this](const auto& c, const auto& r)
        {
            bodies.push_back(r.body);

            const std::string body = R"({"ok":true,"commands":)" + commands +
                                     (trust.isNull() ? "" : ",\"trust\":" + trust.dump()) +
                                     "}";

            c->write(test::TestHttpServer::statusLine(200) +
                     "Content-Type: application/json\r\nContent-Length: " +
                     std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
            c->close();
        }
    };

    bool init();

    void handOver() // what the fleet is now, without the update source
    {
        std::lock_guard lock(server.mutex());

        trust = base::Json().set("file", f.fleet.json()).set("signature", f.fleet.sig());
    }

    void send(const std::vector<std::string>& envelopes)
    {
        std::lock_guard lock(server.mutex());

        commands = "[" + base::Text::join(envelopes, ",") + "]";
    }

    std::string all()
    {
        std::lock_guard lock(server.mutex());

        return base::Text::join(bodies, "\n");
    }

    std::size_t count()
    {
        std::lock_guard lock(server.mutex());

        return bodies.size();
    }
};
