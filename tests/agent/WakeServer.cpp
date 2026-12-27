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
    auto work = [this, text = body.dump(), ms]
    {
        io::HttpRequest r;
        r.method = "POST";
        r.url = url() + "/v1/live";
        r.body = text;
        return test::Fetch::run(std::move(r), ms);
    };

    auto f = std::async(std::launch::async, std::move(work));
    f.wait_for(std::chrono::milliseconds(300));
    return f;
}

fleet::Command WakeServer::command(std::int64_t serial, const std::string& machine)
{
    fleet::Command c;
    c.id = "cmd-" + std::to_string(serial);
    c.serial = serial;
    c.issued = base::Time::now() - std::chrono::seconds(30);
    c.expires = c.issued + std::chrono::hours(1);
    c.action = fleet::CommandAction::CheckNow;
    c.machines = { machine };
    return c;
}
