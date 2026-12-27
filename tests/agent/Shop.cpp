#include "Shop.h"

#include "AgentFixture.h"
#include "Fixture.h"
#include "TestEngine.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/OwnUpdate.h"
#include "updraft/agent/PortalEndpoint.h"

#include <filesystem>

namespace fs = std::filesystem;

void Shop::ownAgent()
{
    f.product = OwnUpdate::kId;
    REQUIRE(writeFile(f.instDir() + "/bin/app.txt", "old"));
    release("9.0.0", "new");
    f.offer(OwnUpdate::kId, Fixture::release());
    cfg.ownUpdate.dir = f.instDir();
    cfg.ownUpdate.confirmMs = 300;
    cfg.swapHelper = UPDRAFT_SWAP_EXE;
    cfg.selfAgentPid = -1; // this test never exits: the helper does not wait for it
    cfg.selfRestartCommand = cfg.selfStopCommand = { CMAKE_COMMAND_PATH, "-E", "true" };
}

void Shop::assign(const std::string& assigned, const std::string& denied)
{
    cfg.stateDir = f.state;
    fs::create_directories(f.state);
    cfg.own = updraft::base::Json()
                  .set("policy_repo", "acme/policy")
                  .set("root_certificate", updraft::base::Crypto::toBase64(cfg.rootCertificate))
                  .set("products", updraft::base::Json::Array{})
                  .dump();
    const std::string machine = Fixture::machineHash(cfg);
    const updraft::base::Json what = updraft::base::Json()
                                         .set("assigned", *updraft::base::Json::parse(assigned))
                                         .set("declined", *updraft::base::Json::parse(denied));
    const std::string text =
        updraft::SettingsFile{ updraft::SettingsSchema::Part::Software, ++serial, machine, f.fleet.start, what }.dump();
    std::string why;
    std::string said;
    updraft::Trust trust = updraft::certs::Certificate::trustIn(f.fleet.root.front());
    REQUIRE_MESSAGE(trust.take(f.fleet.json(), f.fleet.sig(), &why, ""), why);
    const auto log = [&](const std::string&, const std::string& m)
    {
        said += m;
    };

    CentralSettings settings(cfg, log);
    const updraft::base::Json file =
        updraft::base::Json()
            .set("file", text)
            .set("signature", Signatures::file(DocumentKind::Settings, text, f.keys.secretKey));
    CHECK_FALSE(settings.take(updraft::base::Json(updraft::base::Json::Array{ file }), trust, machine,
                              updraft::base::Time::now())); // it counts at once: no restart
    REQUIRE_MESSAGE(settings.serial(updraft::SettingsSchema::Part::Software) == serial, said);
}

TestEngine& Shop::start()
{
    e.reset();
    e = std::make_unique<TestEngine>(cfg);

    if (clock)
    {
        e->setClock(clock);
    }

    std::string why;
    REQUIRE_MESSAGE(e->start(&why), why);
    REQUIRE(runUntilIdle(*e));
    return *e;
}

updraft::base::Json Shop::at(const std::string& id) const
{
    const updraft::base::Json all = e->portal(0);
    for (const updraft::base::Json& p : all["packages"].array())
    {
        if (p["id"].asString() == id)
        {
            return p;
        }
    }

    return {};
}
