#include "Api.h"

#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "support/Answered.h"
#include "support/Process.h"
#include "support/TestAdmin.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"

using namespace updraft;

Api::Api(FleetServer::Options o)
{
    server = std::make_unique<FleetServer>(o);

    std::string err;

    REQUIRE_MESSAGE(server->start(&err), err.c_str());
    updraft::test::TestMachines::of(*server);
    updraft::test::TestAdmin::of(*server);
    base = "http://127.0.0.1:" + std::to_string(server->port());
}

Api::Ran Api::ctl(std::vector<std::string> args, bool yes) const
{
    args.insert(args.begin(), "fleet");
    args.insert(args.end(), { "--server", base });

    test::Process process;
    const test::Answered::Call call =
        yes ? test::Answered::yes(UPDRAFTCTL_EXE, args) : test::Answered::Call{ UPDRAFTCTL_EXE, args };

    process.start(call.program, call.args);
    REQUIRE(process.waitForFinished(60000));
    return { process.exitCode(), process.readAllStandardOutput(), process.readAllStandardError() };
}
