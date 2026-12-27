#include "Relay.h"

#include "../../apps/updraft-fleet-server/CommandQueue.h"
#include "support/Operator.h"
#include "support/SealedScripts.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

#include <chrono>
#include <memory>
#include <string>

using namespace updraft;

bool Relay::init()
{
    std::string err;
    db = db::Database::open("sqlite://:memory:", &err);

    if (!db)
    {
        return false;
    }

    q = std::make_unique<CommandQueue>(*db);

    if (!q->createTables(&err))
    {
        return false;
    }

    fleet::Command c;
    c.id = "cmd-script";
    c.serial = 1;
    c.issued = base::Time::now() - std::chrono::minutes(1);
    c.expires = base::Time::now() + std::chrono::hours(1);
    c.action = fleet::CommandAction::RunScript;
    c.script.interpreter = "sh";
    c.script.body = "echo hi\n";
    c.machines = { kMachine };
    return q->enqueue(test::SealedScripts::sign(c, test::Operator("", {})), base::Time::now(), &id).empty();
}

std::string Relay::add(fleet::CommandAction action, std::int64_t serial, const std::string& product,
                       const std::string& version) const
{
    fleet::Command c;
    c.id = "cmd-" + std::to_string(serial);
    c.serial = serial;
    c.issued = base::Time::now() - std::chrono::minutes(1);
    c.expires = base::Time::now() + std::chrono::hours(1);
    c.action = action;
    c.product = product;
    c.version = version;
    c.machines = { kMachine };
    std::string out;
    q->enqueue(test::SealedScripts::sign(c, test::Operator("", {})), base::Time::now(), &out);
    return out;
}

bool Relay::result(const std::string& command, const std::string& outcome, bool final, const std::string& now) const
{
    updraft::base::Json o;
    o.set("type", "command_result")
        .set("machine", kMachine)
        .set("command", command)
        .set("outcome", outcome)
        .set("code", final ? "" : "started");
    return q->storeResult(o, now);
}

bool Relay::chunk(std::int64_t seq, const std::string& stream, const std::string& data) const
{
    updraft::base::Json o;
    o.set("type", "command_output")
        .set("machine", kMachine)
        .set("command", id)
        .set("seq", seq)
        .set("stream", stream)
        .set("data", data);
    return q->storeOutput(o, "2026-12-20T10:00:00Z");
}
