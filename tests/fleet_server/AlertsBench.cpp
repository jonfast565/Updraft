#include "AlertsBench.h"

#include "../../libs/fleet_server/src/AlertDesk.h"
#include "../../libs/fleet_server/src/FleetServer.h"
#include "support/Bytes.h"
#include "support/DeadlineTimer.h"
#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/Fetch.h"
#include "support/Log.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/RegexMatch.h"
#include "support/RegexMatchIterator.h"
#include "support/Sys.h"
#include "support/TestMachines.h"
#include "support/Uuid.h"
#include "updraft/rule_lang/Diagnostic.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/Token.h"

using namespace updraft;

base::Json AlertsBench::telemetry(const std::string& machine, const std::string& label, base::Json facts, int interval)
{
    return base::Json()
        .set("type", "telemetry")
        .set("machine", machine)
        .set("platform", "macos-arm64")
        .set("agent", "1.0.0")
        .set("label", label)
        .set("check_interval_minutes", interval)
        .set("facts", std::move(facts));
}

base::Json AlertsBench::diskRule()
{
    return base::Json().set("rules", base::Json::Array
    {
        base::Json()
            .set("id", "disk")
            .set("title", "Room on the disk")
            .set("fact", "disk.free_gb")
            .set("op", "ge")
            .set("value", 10)
    });
}

void AlertsBench::start()
{
    AlertSender::Options quick;
    quick.timeout = std::chrono::milliseconds(3000);

    const auto isInLine = [this](const std::string& m)
    {
        return line.contains(m);
    };

    const auto countChange = [this]
    {
        ++changes;
    };

    desk = std::make_unique<AlertDesk>(*s.db, *s.machines, *s.audit, AlertDesk::Around
    {
        isInLine,
        countChange,
        quick
    });
    REQUIRE(desk->open(now));
}

void AlertsBench::mailOn()
{
    set.mail.on = true;
    set.mail.server = "127.0.0.1";
    set.mail.port = sink.port();
    set.mail.security = "none";
    set.mail.from = "updraft@example.com";
    set.mail.to = { "ann@example.com" };
}

std::vector<AlertStore::Alert> AlertsBench::raised() const
{
    auto all = AlertStore(*s.db).open();

    const auto matches = [](const AlertStore::Alert& a)
    {
        return a.raised.empty();
    };

    std::erase_if(all, matches);
    return all;
}
