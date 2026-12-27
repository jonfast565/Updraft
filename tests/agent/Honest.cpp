#include "Honest.h"

#include "Answer.h"
#include "support/FleetServerTest.h"
#include "support/Joined.h"
#include "support/Operator.h"
#include "support/TestUtil.h"
#include "support/Vouching.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet/CommandReview.h"

#include <memory>
#include <string>

bool Honest::init(bool knowsTrust)
{
    if (!prepare())
    {
        return false;
    }

    FleetServer::Options options;
    options.http.maxRequest = 256 * 1024;
    options.adminToken = "admin";
    options.keepBodies = true;
    options.updates.folder = f.root + "/updates";
    options.rootFile = f.root + "/fleet-root.pem";

    if (!writeFile(options.rootFile, f.fleet.root.front().pem()) || !base::Fs::makeDirs(options.updates.folder))
    {
        return false;
    }

    if (knowsTrust)
    {
        tellServer();
    }

    server = std::make_unique<FleetServer>(options);

    std::string err;
    if (!FleetServerTest::start(*server, &err))
    {
        return false;
    }

    cfg.report.url = url() + "/v1/report";
    test::Joined::in(cfg.stateDir, me, key, {}, base::Time::now(), test::TestMachines::joinAs(*server, me, key));
    test::Vouching::by(f.fleet, f.publisher, *server, me);
    return true;
}

Answer Honest::approve(const std::string& id, const test::Operator& by) const
{
    for (auto& r :
         fleet::CommandReview::openAll(call("GET", "/admin/pending").body, f.fleet.trust(), base::Time::now(), nullptr))
    {
        if (r.command().id != id)
        {
            continue;
        }

        if (const auto opened = sealed_script::ScriptSealer::open(r.command(), by.pair.secretKey, nullptr))
        {
            r.setScript(*opened);
        }

        return call("POST", "/admin/pending/" + id + "/cosign", r.approve(by.pair.secretKey, base::Time::now()).body);
    }

    return {};
}
