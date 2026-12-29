#include "Fleet.h"

#include "support/TestAdmin.h"

#include "Fixture.h"
#include "support/Bytes.h"
#include "support/DeadlineTimer.h"
#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/Fetch.h"
#include "support/FleetServerTest.h"
#include "support/Log.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/RegexMatch.h"
#include "support/RegexMatchIterator.h"
#include "support/Sys.h"
#include "support/Uuid.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::agent;

void Fleet::init()
{
    std::string why;

    REQUIRE(FleetServerTest::start(server, &why));
    REQUIRE(f.init());
    f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
    f.setPolicy(1, "1.0.0");
    cfg = f.config();
    cfg.report.url = url() + "/v1/report";
    ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
    cfg.report.commands = true;
    me = agenttest::Fixture::machineHash(cfg);
}

void Fleet::push(const std::string& id, std::int64_t serial) const
{
    fleet::CommandTarget target;
    target.machines = { me };
    auto built = fleet::CommandBuilder::buildWake({ { kMac, kOther } }, target, base::Time::now(), serial);

    REQUIRE_MESSAGE(built.command, built.error);
    built.command->id = id;

    const auto result =
        test::Fetch::run("POST", url() + "/admin/commands", ::updraft::test::TestAdmin::kToken, f.sign(*built.command));

    REQUIRE_MESSAGE(result.status == 200, result.body);
}

bool Fleet::until(const std::function<bool()>& done)
{
    auto last = std::chrono::steady_clock::now() - std::chrono::seconds(1);

    const auto isDoneOrChecks = [&]
    {
        if (std::chrono::steady_clock::now() - last > std::chrono::milliseconds(200))
        {
            engine->checkNow();
            last = std::chrono::steady_clock::now();
        }

        return done();
    };

    return test::Wait::waitFor(isDoneOrChecks, 15000);
}
