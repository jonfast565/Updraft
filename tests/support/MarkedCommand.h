// +--------------------------------------------------------------------------------------------------+
// | File:        MarkedCommand.h                                                                     |
// | Description: A fleet server that calls a script automatic and hands out output that no machine   |
// |              wrote.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A fleet server that says a script was automatic and hands out output that no machine wrote, or that it opened itself:
// its answers, for whoever asks by a function, and over HTTP for programs.
#include "Compare.h"
#include "Current.h"
#include "Main.h"
#include "Rows.h"
#include "SealedScripts.h"
#include "Skip.h"
#include "Suite.h"
#include "Teardowns.h"
#include "Test.h"
#include "TestFleet.h"
#include "TestHttpServer.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandSigner.h"
#include "Wait.h"

#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::test
{

class MarkedCommand
{
public:
    using Json = base::Json;
    static constexpr const char* kId = "cmd-1";
    static constexpr const char* kMachine = "aaaa000011112222";
    static constexpr const char* kInvented = "all is well";

    TestFleet fleet;
    // secret keys: a person's, and automation's, which the server has
    std::string alex;
    std::string bot;
    std::string envelope;          // what it gives as the signed command
    std::string sealed = "opened"; // what it says of its own output
    bool ordinary = false;         // the command's own output, too, is clear text; else nobody here opens it
    bool marked = true;            // it says the command was automatic
    bool removed = false;          // it says that retention took some of the output
    std::vector<std::string> machines{ kMachine };
    std::string action = "run-script"; // what it says the command was
    std::map<std::string, int> asked;  // by path, without what follows '?'

    explicit MarkedCommand(base::TimePoint now = base::Time::now())
        : fleet(now)
    {
        alex = fleet.person("alex", { "command:run-script" });
        bot = fleet.automation("bot", { "command:run-script" }, { kMachine });
        envelope = byPerson();
    }

    fleet::Command script(const std::string& account, const std::string& id = kId) const
    {
        fleet::Command command = Operators::script(1, kMachine);
        command.id = id;
        command.account = account;
        command.issued = fleet.start + std::chrono::minutes(1);
        command.expires = command.issued + std::chrono::hours(1);

        return command;
    }

    static std::string sign(const fleet::Command& c, const std::string& secret)
    {
        return fleet::CommandSigner::sign(SealedScripts::unread(c, secret), secret);
    }

    std::string noScriptByPerson() const
    {
        fleet::Command command = script("alex");
        command.action = fleet::CommandAction::CheckNow;
        command.script = {};

        return fleet::CommandSigner::sign(command, alex);
    }

    std::string byPerson() const { return sign(script("alex"), alex); }

    std::string byAutomation(const std::string& id = kId) const { return sign(script("bot", id), bot); }

    Json answer(const std::string& target) // null: 404
    {
        const std::string path = target.substr(0, target.find('?'));
        const std::string command = std::string("/admin/commands/") + kId;

        ++asked[path];

        if (path == "/admin/machines")
        {
            return Json().set(
                "machines",
                Json(Json::Array{ Json().set("id", kMachine).set("label", "web01").set("presence", "Online") }));
        }

        if (path == "/admin/commands")
        {
            return Json().set(
                "commands",
                Json(Json::Array{ about().set("id", kId).set("automatic", marked ? Json(Json::Object{}) : Json()) }));
        }

        if (path == command + "/machines")
        {
            return about().set("command", kId).set("automatic", marked).set("machines", results());
        }

        if (path == command + "/envelope")
        {
            return envelope.empty() ? Json() : Json().set("command", kId).set("envelope", *Json::parse(envelope));
        }

        if (path == command + "/output")
        {
            return output(ordinary ? clear() : Json().set("seq", 1).set("stream", "sealed").set("data", "AAAA"));
        }

        if (path == std::string("/admin/automation/runs/") + kId + "/output")
        {
            Json json = output(clear());

            return sealed.empty() ? json : json.set("sealed", sealed);
        }

        return {};
    }

    // The same over HTTP, until this is gone.
    std::string serve()
    {
        const auto answerRequest =
            [this](const std::shared_ptr<TestHttpServer::Connection>& c, const TestHttpServer::Request& r)
        {
            const Json json = answer(r.target);
            const std::string body = json.isNull() ? R"({"ok":false,"message":"no such thing"})" : json.dump();

            c->write(TestHttpServer::statusLine(json.isNull() ? 404 : 200) +
                     "Content-Type: application/json\r\nConnection: close\r\nContent-Length: " +
                     std::to_string(body.size()) + "\r\n\r\n" + body);
            c->close();
        };

        m_http = std::make_unique<TestHttpServer>(answerRequest);
        REQUIRE(m_http->start());

        std::string base = m_http->baseUrl();

        base.pop_back();
        return base;
    }

    std::mutex& mutex() { return m_http->mutex(); } // for changing what it says while it serves

private:
    Json about() const
    {
        return Json()
            .set("action", action)
            .set("subject", "")
            .set("version", "")
            .set("sent", "2026-12-20T09:59:00Z")
            .set("expires", "2026-12-20T10:59:00Z")
            .set("expired", true)
            .set("targets", Json().set("machines", Json(Json::Array{ kMachine })));
    }

    Json results() const
    {
        Json list = Json::Array{};

        for (const std::string& m : machines)
        {
            list.push(result().set("machine", m));
        }

        return list;
    }

    static Json result()
    {
        return Json()
            .set("machine", kMachine)
            .set("outcome", "applied")
            .set("code", "")
            .set("final", true)
            .set("exit_code", 0)
            .set("timed_out", false)
            .set("bytes", 11)
            .set("truncated", false)
            .set("checks", Json(Json::Array{}))
            .set("output_bytes", 11);
    }

    static Json clear() { return Json().set("seq", 1).set("stream", "out").set("data", std::string(kInvented) + "\n"); }

    Json output(const Json& chunk) const
    {
        Json json;

        if (removed)
        {
            json.set("removed", Json().set("at", "2026-12-20T12:00:00Z").set("reason", "age").set("unfinished", 1));
        }

        return json.set("chunks", Json(Json::Array{ chunk }))
            .set("next", 1)
            .set("more", false)
            .set("final", true)
            .set("truncated", false)
            .set("outcome", "applied")
            .set("action", action)
            .set("automatic", marked);
    }

    std::unique_ptr<TestHttpServer> m_http;
};

} // namespace updraft::test
