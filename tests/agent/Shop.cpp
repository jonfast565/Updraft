#include "Shop.h"

#include "AgentFixture.h"
#include "Fixture.h"
#include "TestEngine.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/PortalEndpoint.h"
#include "updraft/agent/SoftwarePortal.h"
#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegValue.h"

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

#ifdef MSI_STAND_IN
void Shop::ownPackage()
{
    ownAgent();
    cfg.ownUpdate.installer = MSI_STAND_IN;

    const std::string target = f.instDir() + "/version";
    const std::string kept = f.root + "/cached.msi";

    REQUIRE((writeFile(target, "1") && writeFile(kept, target + "\n1\n0\n")));

    std::string why;
    const auto registry = updraft::uds::Registry::open(cfg.system.sysRoot, &why);

    REQUIRE_MESSAGE(registry, why);
    REQUIRE(registry->set("HKLM\\Software\\Updraft", "InstalledBy", { "sz", "msi" }, &why));
    REQUIRE(registry->set("HKLM\\Software\\Updraft", "LocalPackage", { "sz", kept }, &why));
    REQUIRE(registry->set("HKLM\\Software\\Updraft", "PackageName", { "sz", "updraft-1.msi" }, &why));

    releaseOwn("9.0.0", "-msi", "Updraft.msi", target + "\n2\n0\n");
}
#endif

void Shop::releaseOwn(const std::string& version, const std::string& kind, const std::string& name,
                      const std::string& package)
{
    const auto artifact = [](const std::string& platform, const std::string& asset, const std::string& bytes)
    {
        return updraft::base::Json()
            .set("platform", platform)
            .set("asset", asset)
            .set("size", double(bytes.size()))
            .set("sha256", updraft::base::Crypto::sha256Hex(bytes));
    };

    const std::string manifest = updraft::base::Json()
                                     .set("product", OwnUpdate::kId)
                                     .set("version", version)
                                     .set("released", "2026-12-01T10:00:00Z")
                                     .set("artifacts", updraft::base::Json(updraft::base::Json::Array
                                     {
                                         artifact(cfg.platform, "Updraft.upkg", "for the others"),
                                         artifact(cfg.platform + kind, name, package)
                                     }))
                                     .dump();

    f.gh.addAsset("acme", "app", "v" + version, name, package);
    f.gh.addAsset("acme", "app", "v" + version, "Updraft.upkg", "for the others");
    f.gh.addAsset("acme", "app", "v" + version, "updraft.manifest.json", manifest);
    f.gh.addAsset("acme", "app", "v" + version, "updraft.manifest.json.sig",
                  std::string(Signatures::file(DocumentKind::Release, std::string_view(manifest),
                                               std::string_view(f.keys.secretKey))));
}

void Shop::ownDeb(bool kept)
{
    ownAgent();
    cfg.platform = "linux-x64";

    const std::string target = f.instDir() + "/version";
    const std::string tools = cfg.system.sysRoot + "/usr/bin/";
    const std::string running = OwnUpdate::running().toString();

    const auto script = [&](const std::string& name, const std::string& text)
    {
        REQUIRE(writeFile(tools + name, "#!/bin/sh\n" + text));
        fs::permissions(tools + name, fs::perms::owner_all);
    };

    // each package is a text file: the file to write and what goes into it
    script("apt-get", "for f; do :; done\n{ read -r at; read -r is; } < \"$f\"\nprintf %s \"$is\" > \"$at\"\n");
    script("apt-mark", "[ -e " + f.root + "/held ] && echo updraft-agent\nexit 0\n");
    script("dpkg-query", "shift 2; for p; do echo \"updraft-agent: $p\"; done\n");
    REQUIRE(writeFile(cfg.system.sysRoot + "/var/lib/dpkg/status", "Package: updraft-agent\n"));
    REQUIRE((writeFile(target, "1") && writeFile(f.instDir() + "/bin/updraftd", "program")));
    releaseOwn("9.0.0", "-deb", "updraft-agent_9.deb", target + "\n2\n");

    if (kept)
    {
        releaseOwn(running, "-deb", "updraft-agent_1.deb", target + "\n1\n");
    }
}

void Shop::desktop() const
{
    const std::string windows = "HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";

    fs::create_directories(cfg.system.sysRoot + "/usr/share/xsessions");

    std::string why;
    const auto registry = updraft::uds::Registry::open(cfg.system.sysRoot, &why);

    REQUIRE_MESSAGE(registry, why);
    REQUIRE(registry->set(windows, "CurrentBuildNumber", { "sz", "26100" }, &why));
    REQUIRE(registry->set(windows, "InstallationType", { "sz", "Client" }, &why));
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
    const updraft::base::Json all = e->portal().list(0);
    for (const updraft::base::Json& p : all["packages"].array())
    {
        if (p["id"].asString() == id)
        {
            return p;
        }
    }

    return {};
}
