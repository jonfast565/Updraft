#include "WakeServer.h"

#include "support/Fetch.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

#include <future>

using namespace updraft;

std::future<test::Fetch::Answer> WakeServer::wait(const base::Json& body, int ms) const
{
    auto work = [at = url() + "/v1/live", text = body.dump(), ms]
    {
        io::HttpRequest request;
        request.method = "POST";
        request.url = at;
        request.body = text;

        return test::Fetch::run(std::move(request), ms);
    };

    auto async = std::async(std::launch::async, std::move(work));

    async.wait_for(std::chrono::milliseconds(300));
    return async;
}

fleet::Command WakeServer::command(std::int64_t serial, const std::string& machine)
{
    fleet::Command command;
    command.id = "cmd-" + std::to_string(serial);
    command.serial = serial;
    command.issued = base::Time::now() - std::chrono::seconds(30);
    command.expires = command.issued + std::chrono::hours(1);
    command.action = fleet::CommandAction::CheckNow;
    command.machines = { machine };

    return command;
}
