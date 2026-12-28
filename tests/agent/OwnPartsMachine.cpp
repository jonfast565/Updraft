#include "OwnPartsMachine.h"

#include "AgentFixture.h"
#include "TestEngine.h"

OwnPartsMachine::OwnPartsMachine(const std::string& part)
{
    REQUIRE(f.init());
    f.product = part;
    cfg = f.config();
    cfg.products.clear();
    cfg.scope = Scope::System;
    cfg.platform = kPlatform;
    cfg.allowForeignTarget = true;
    base::Fs::makeDirs(cfg.system.sysRoot + "/usr/share/xsessions"); // it has a desktop
    cfg.ownUpdate.dir = f.root + "/opt/updraft";
    cfg.ownUpdate.confirmMs = 1500;
    cfg.ownUpdate.timeoutMs = 6000;
}

void OwnPartsMachine::release(const std::string& version, const std::string& lasts)
{
    std::string why;

    f.sectionExtra = "  FileWrite \"$INSTDIR/version\" \"$VERSION\"\n";

    const auto package = f.makePackage(version, { { "lasts", lasts } }, &why, kPlatform);

    REQUIRE_MESSAGE(!package.pkg.empty(), why);

    const std::string manifest =
        "{\"product\":\"" + id() + "\",\"version\":\"" + version +
        "\",\"released\":\"2026-12-01T10:00:00Z\",\"artifacts\":[{\"platform\":\"" + kPlatform + "\",\"asset\":\"" +
        package.asset + "\",\"size\":" + std::to_string(package.pkg.size()) + ",\"sha256\":\"" + package.sha + "\"}]}";
    const std::string tag = "v" + version;

    f.gh.addAsset("acme", "app", tag, package.asset, package.pkg);
    f.gh.addAsset("acme", "app", tag, "manifest.json", manifest);
    f.gh.addAsset("acme", "app", tag, "manifest.json.sig",
                  std::string(Signatures::file(DocumentKind::Release, std::string_view(manifest),
                                               std::string_view(f.keys.secretKey))));
}

TestEngine& OwnPartsMachine::start()
{
    e.reset();
    e = std::make_unique<TestEngine>(cfg);
    e->setOpenAppInterval(std::chrono::milliseconds(100));

    const auto open = [this]
    {
        ++opened;
        return std::string();
    };

    e->setWindowOpener(open);

    std::string why;

    REQUIRE_MESSAGE(e->start(&why), why);
    REQUIRE(runUntilIdle(*e));
    return *e;
}
