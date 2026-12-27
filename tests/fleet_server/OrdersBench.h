// +--------------------------------------------------------------------------------------------------+
// | File:        OrdersBench.h                                                                       |
// | Description: Kim, who may do everything a person may, gives orders to `machine` and reads what   |
// |              comes back, as the console does.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OldBench.h"
#include "support/Operator.h"
#include "support/SealedScripts.h"
#include "updraft/sealed_script/PageReader.h"

#include <string>
#include <vector>

namespace updraft::test
{

using base::Json;
using base::Time;

// Kim, who may do everything a person may, gives orders to `machine` and reads what comes back, as the console does.
struct OrdersBench : OldBench
{
    std::string kim;
    std::string machine;
    std::int64_t serial = std::chrono::duration_cast<std::chrono::seconds>(Time::now().time_since_epoch()).count();

    OrdersBench()
        : kim(fleet.person("kim", Operator::everything().rights(), "Kim"))
    {
        publishFleet();
    }

    fleet::Command command(fleet::CommandAction action)
    {
        fleet::Command c;
        c.id = "c-" + std::to_string(++serial);
        c.account = "kim";
        c.serial = serial;
        c.issued = std::chrono::floor<std::chrono::seconds>(Time::now()) - std::chrono::minutes(1);
        c.expires = c.issued + std::chrono::hours(12);
        c.action = action;
        c.machines = { machine };
        return c;
    }

    fleet::Command script(const std::string& body, const std::string& interpreter = "cmd")
    {
        fleet::Command c = command(fleet::CommandAction::RunScript);
        c.script.interpreter = interpreter;
        c.script.body = body;
        return SealedScripts::of(c, { { machine, OldBench::machine().key } }, kim);
    }

    std::string send(const fleet::Command& c)
    {
        const auto a = post("/admin/commands", *Json::parse(fleet::CommandSigner::sign(c, kim)));
        REQUIRE_MESSAGE(a.status == 200, a.text);
        return c.id;
    }

    // "applied", "refused old-system"
    std::string result(const std::string& id)
    {
        const Json known = s->call("GET", "/admin/commands/" + id + "/machines", admin).body;
        for (const Json& m : known["machines"].array())
        {
            if (m["machine"].asString() == machine)
            {
                return m["outcome"].asString() + (m["code"].asString().empty() ? "" : " " + m["code"].asString());
            }
        }

        return "nothing";
    }

    std::string outputOf(const std::string& id, std::int64_t after = 0) const
    {
        return "/admin/commands/" + id + "/output?machine=" + machine + "&after=" + std::to_string(after);
    }

    Json output(const std::string& id, std::int64_t after = 0)
    {
        return s->call("GET", outputOf(id, after), admin).body;
    }

    Json read(const std::string& id, const std::string& secret)
    {
        const auto machineKeys = [this](const std::string&)
        {
            return std::vector<std::string>{ OldBench::machine().key };
        };

        sealed_script::PageReader reader(machineKeys);
        reader.addKey(secret);
        return reader.read(outputOf(id), output(id));
    }

    static std::string text(const Json& page)
    {
        std::string out;

        for (const Json& c : page["chunks"].array())
        {
            out += c["data"].asString();
        }

        return out;
    }

    // The sealed archive of a collect command, as BundleReader takes it.
    std::string files(const std::string& id)
    {
        std::string base64;

        std::int64_t after = 0;
        for (Json page = Json().set("more", true); page["more"].asBool(); after = page["next"].asInt())
        {
            page = output(id, after);

            for (const Json& c : page["chunks"].array())
            {
                if (c["stream"].asString() == "file")
                {
                    base64 += c["data"].asString();
                }
            }
        }

        return base64;
    }
};

} // namespace updraft::test
