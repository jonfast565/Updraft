// +--------------------------------------------------------------------------------------------------+
// | File:        AutomationBench.h                                                                   |
// | Description: A fleet whose server has automation for one real machine, which a person vouched    |
// |              for, and an admin's access key that may use it.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OldBench.h"
#include "OldPc.h"
#include "OrdersBench.h"
#include "updraft/certs/MachineVouch.h"
#include "updraft/model/MachineName.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::test
{

using accounts::Role;
using base::Text;

// A fleet whose server has automation for one real machine, which a person vouched for, and an admin's access key
// that may use it.
struct AutomationBench : OrdersBench
{
    static constexpr const char* kSaid = "all quiet\r\n";

    static Json json(const std::string& text)
    {
        std::string why;
        const auto parsed = Json::parse(text, &why);

        REQUIRE_MESSAGE(parsed, (why + text));
        return *parsed;
    }

    OldPc pc;
    std::string eve;
    std::string key;
    int ran = 0;

    // `more`: of the machine's own settings. `prepare`: before the machine first runs.
    explicit AutomationBench(bool ownerTakesThem = true, bool vouched = true, const Json& more = {},
                             const std::function<void(OldPc&)>& prepare = {})
        : pc(*this, "OLDPC", code(), settings(ownerTakesThem, more))
    {
        if (prepare)
        {
            prepare(pc);
        }

        Json config = json(*Fs::readFile(pc.folder + "/config.jsn", 1 << 20));

        config.set("report", Json(config["report"]).set("identify", true)); // the server knows its name
        REQUIRE(Fs::writeFileAtomic(pc.folder + "/config.jsn", config.dump()));
        REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
        machine = OldBench::machine().machine;

        if (vouched)
        {
            vouch();
        }

        pc.m.onRun = [this](const legacy::RunRequest& r)
        {
            ++ran;
            REQUIRE(Fs::writeFileAtomic(r.output, kSaid));
        };

        automateAs = "bot";
        mcp = true;
        again();
        s->add("eve", Role::Admin);
        eve = s->token("eve");
        s->enroll(eve);
        key = accessKey("read private change run");
    }

    void again() // at the address that the machine knows
    {
        oldClientsPort = s->server().oldClientsPort();
        open();
    }

    static Json settings(bool automation, const Json& more)
    {
        Json out = Json()
                       .set("scripts", Json().set("enabled", true).set("interpreters", Json(Json::Array{ "cmd" })))
                       .set("automation", Json().set("enabled", automation));

        for (const auto& [name, value] : more.object())
        {
            out.set(name, value);
        }

        return out;
    }

    Json listed()
    {
        const Json all = s->call("GET", "/admin/machines", admin).body;
        for (const Json& m : all["machines"].array())
        {
            if (m["id"].asString() == machine)
            {
                return m;
            }
        }

        return {};
    }

    void vouch()
    {
        certs::EnrolledMachine otherMachine;

        for (const Json& m : machines().array())
        {
            const auto one = certs::EnrolledMachine::read(m, OldBench::now(), fleet.root, { sam });
            if (one && one->machine == machine)
            {
                otherMachine = *one;
            }
        }

        REQUIRE(!otherMachine.key.empty());

        const auto mine = certs::Certificate::parse(now().file()->find("sam")->certificates.back().x509, nullptr);

        REQUIRE(mine);

        const auto answer = post(
            "/admin/machines/" + machine + "/vouch",
            Json().set("vouch", certs::MachineVouch::make(machine, otherMachine.key, MachineName::reported(listed()),
                                                          *mine, sam, Time::now())));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
    }

    std::string accessKey(const std::string& scopes, const std::string& name = "bot")
    {
        Json list = Json::Array{};

        for (const std::string& w : Text::split(scopes, ' '))
        {
            list.push(w);
        }

        const auto answer = s->call(
            "POST", "/admin/access-keys", eve,
            Json().set("password", AccountsServer::kPassword).set("name", name).set("scopes", list).set("days", 30));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
        return answer.body["key"].asString();
    }

    void grant(std::vector<std::string> may =
    {
        "command:run-script", "command:check-now", "command:restart", "command:job"
    },
               Account::Kind kind = Account::Kind::Automation)
    {
        const auto approveRequest = [&](const certs::RenewalRound& r, certs::TrustEditor& e)
        {
            REQUIRE(r.requests.size() == 1);
            UPDRAFT_COMPARE(r.requests[0].account(), std::string("bot"));
            UPDRAFT_COMPARE(e.add(r.requests[0].request(), { kind, "", may, { machine } }, days(30)), std::string());
        };

        const auto one = atTheRoot(approveRequest);

        REQUIRE_MESSAGE(one.status == 200, one.text);
    }

    struct Said
    {
        std::string failure;
        Json value;
    };

    Said tool(const std::string& name, const Json& arguments, const std::string& with = {})
    {
        s->clock += 2;

        const auto answer = s->call("POST", "/mcp", with.empty() ? key : with,
                                    Json()
                                        .set("jsonrpc", "2.0")
                                        .set("id", 1)
                                        .set("method", "tools/call")
                                        .set("params", Json().set("name", name).set("arguments", arguments)));

        if (answer.body.contains("error"))
        {
            return { answer.body["error"]["message"].asString(), {} };
        }

        const Json& result = answer.body["result"];

        REQUIRE_MESSAGE(result.isObject(), answer.text);

        if (result["isError"].asBool())
        {
            return { result["content"][0]["text"].asString(), {} };
        }

        return { {}, result["structuredContent"] };
    }

    Json args(const std::string& body = "dir\n", const std::string& on = {}) const
    {
        Json machines = Json::Array{};

        machines.push(on.empty() ? machine : on);
        return Json()
            .set("interpreter", "cmd")
            .set("body", body)
            .set("reason", "to see what is there")
            .set("machines", machines);
    }

    std::string runs(const Json& a)
    {
        const auto currentTool = tool("run_script", a);

        REQUIRE_MESSAGE(currentTool.failure.empty(), currentTool.failure);
        return currentTool.value["id"].asString();
    }

    std::size_t queued() { return s->call("GET", "/admin/commands", admin).body["commands"].size(); }

    Json automation() { return s->call("GET", "/admin/automation", admin).body["automation"]; }
};

} // namespace updraft::test
