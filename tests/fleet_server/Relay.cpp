#include "Relay.h"

#include "../../libs/server_stores/src/CommandQueue.h"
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

    fleet::Command command;
    command.id = "cmd-script";
    command.serial = 1;
    command.issued = base::Time::now() - std::chrono::minutes(1);
    command.expires = base::Time::now() + std::chrono::hours(1);
    command.action = fleet::CommandAction::RunScript;
    command.script.interpreter = "sh";
    command.script.body = "echo hi\n";
    command.machines = { kMachine };

    return q->enqueue(test::SealedScripts::sign(command, test::Operator("", {})), base::Time::now(), &id).empty();
}

std::string Relay::add(fleet::CommandAction action, std::int64_t serial, const std::string& product,
                       const std::string& version) const
{
    fleet::Command command;
    command.id = "cmd-" + std::to_string(serial);
    command.serial = serial;
    command.issued = base::Time::now() - std::chrono::minutes(1);
    command.expires = base::Time::now() + std::chrono::hours(1);
    command.action = action;
    command.product = product;
    command.version = version;
    command.machines = { kMachine };
    std::string out;

    q->enqueue(test::SealedScripts::sign(command, test::Operator("", {})), base::Time::now(), &out);
    return out;
}

bool Relay::result(const std::string& command, const std::string& outcome, bool final, const std::string& now) const
{
    updraft::base::Json json;

    json.set("type", "command_result")
        .set("machine", kMachine)
        .set("command", command)
        .set("outcome", outcome)
        .set("code", final ? "" : "started");
    return q->results().storeResult(json, now);
}

bool Relay::chunk(std::int64_t seq, const std::string& stream, const std::string& data) const
{
    updraft::base::Json json;

    json.set("type", "command_output")
        .set("machine", kMachine)
        .set("command", id)
        .set("seq", seq)
        .set("stream", stream)
        .set("data", data);
    return q->results().storeOutput(json, "2026-12-20T10:00:00Z");
}
