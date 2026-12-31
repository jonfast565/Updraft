// +--------------------------------------------------------------------------------------------------+
// | File:        Fixture.h                                                                           |
// | Description: The common ground of the agent's tests: a fake GitHub, a test fleet, a folder and   |
// |              published releases.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Published.h"
#include "support/FakeGitHub.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/JsonOps.h"
#include "support/Log.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Sys.h"
#include "support/TempDir.h"
#include "support/TestCatalogue.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/github/Release.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/ipc/ServerCheck.h"
#include "updraft/machine_care/ServiceSpec.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Grant.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Signatures.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageInfo.h"
#include "updraft/state/ProductRecord.h"
#include "updraft/state/StateDb.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Target.h"

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using updraft::test::readAll;
using updraft::test::writeFile;

namespace agenttest
{

class Fixture
{
public:
    test::FakeGitHub gh;
    ::updraft::test::Operator publisher =
        ::updraft::test::Operator::everything("Pat"); // signs whatever a test does not give another key for
    ::updraft::base::Crypto::KeyPair& keys = publisher.pair;
    ::updraft::test::TestFleet fleet = makeFleet(publisher);
    ::updraft::test::TempDir dir;
    std::string root;
    std::string state;
    std::unordered_map<std::string, std::int64_t> pkgAssetId;   // version -> release asset id of the package
    std::unordered_map<std::string, std::int64_t> deltaAssetId; // version -> asset id of its delta

    std::unordered_map<std::string, std::string> manifests; // version -> the manifest as published

    bool init()
    {
        if (!gh.start() || !dir.isValid())
        {
            return false;
        }

        root = ::updraft::test::FileInfo(dir.path()).canonicalFilePath();
        state = root + "/state";
        publishTrust();
        return true;
    }

    static ::updraft::test::TestFleet makeFleet(const ::updraft::test::Operator& p)
    {
        // from before the days the suites set their clocks to, until long after today
        auto fleet = ::updraft::test::Operators::fleet({ &p }, {},
                                                       ::updraft::base::Time::parseIso("2026-12-01T00:00:00Z").value(),
                                                       3000 * ::updraft::test::TestFleet::kDay);

        for (const char* right : { Right::kRelease, Right::kPolicy, Right::kSoftware, Right::kGrant })
        {
            fleet.account(p.id()).may.push_back(right);
        }

        return fleet;
    }

    // Puts the trust file where the machines look, as `fleet` says now.
    void publishTrust()
    {
        gh.setFile("acme", "policy", "trust.json", fleet.json());
        gh.setFile("acme", "policy", "trust.json.sig", fleet.sig());

        if (!fleet.roots().empty())
        {
            gh.setFile("acme", "policy", "roots.json", fleet.roots());
        }

        if (staticRoot.empty())
        {
            return;
        }

        writeFile(staticRoot + "/trust.json", fleet.json());
        writeFile(staticRoot + "/trust.json.sig", fleet.sig());
    }

    std::string sign(updraft::fleet::Command c) const
    {
        return ::updraft::test::Operators::sign(std::move(c), publisher);
    }

    // the catalogue; each change is published at once

    test::TestCatalogue software;
    Catalog& catalog = software.catalog;

    // Offers a package, or changes it: `change` gets the entry before it is signed. The number of its grant rises each
    // time.
    void offer(const std::string& id, Grant g = {}, const std::function<void(Catalog::Package&)>& change = {})
    {
        software.offer(id, std::move(g), keys.secretKey, fleet.start, change);
        publishCatalog();
    }

    static Grant release(const std::string& repo = "acme/app") { return test::TestCatalogue::release(repo); }

    static Grant system(std::map<std::string, std::string> names)
    {
        return test::TestCatalogue::system(std::move(names));
    }

    // The grant that lets the vendor's installer of a product run.
    void allowVendor(std::vector<std::string> hosts = {}, std::vector<std::string> licenses = {},
                     const std::string& id = "acme-app")
    {
        offer(id, test::TestCatalogue::vendor(std::move(hosts), std::move(licenses), "acme/app"));
    }

    void withdraw(const std::string& id)
    {
        software.drop(id);
        publishCatalog();
    }

    void publishCatalog()
    {
        const auto [text, sig] = software.next(keys.secretKey, fleet.start);

        gh.setFile("acme", "policy", Catalog::kName, text);
        gh.setFile("acme", "policy", std::string(Catalog::kName) + ".sig", sig);

        if (!staticRoot.empty())
        {
            writeFile(staticRoot + "/" + Catalog::kName, text);
            writeFile(staticRoot + "/" + Catalog::kName + ".sig", sig);
        }
    }

    static std::string host() { return ::updraft::base::Platform::currentPlatformId(); }

    // Builds a package for `version`; `files` become the payload below bin/.
    Published makePackage(const std::string& version, const std::map<std::string, std::string>& files, std::string* why,
                          const std::string& platform = {})
    {
        const std::string payload = root + "/payload-" + version;

        for (auto it = files.cbegin(); it != files.cend(); ++it)
        {
            if (writeFile(payload + "/bin/" + it->first, it->second))
            {
                continue;
            }

            if (why)
            {
                *why = "cannot write payload";
            }

            return {};
        }

        std::string src = ::updraft::base::Text::qtArg(std::string(R"(
Product ")") + product + std::string(R"("
Name "Acme"
Version "%1"
InstallDir "$HOME/acme"
Section "Core" CORE /required
  SetOutPath "$INSTDIR"
  File /r "bin"
SectionEnd
)"),
                                                       version);

        if (!sectionExtra.empty())
        {
            src.insert(src.find("SectionEnd"), sectionExtra);
        }

        uds::CompileOptions co;
        const std::string plat = platform.empty() ? host() : platform;
        co.target = *uds::Target::parse(plat);
        co.payloadDir = payload;
        const auto compiled = uds::compileSource("acme.uds", src, co);

        if (!compiled.ok())
        {
            if (why)
            {
                *why = (compiled.diagnostics.empty() ? std::string() : compiled.diagnostics.front().toString());
            }

            return {};
        }

        const std::string out =
            root + "/acme-" + version + (platform.empty() ? std::string() : "-" + platform) + ".upkg";

        pkg::PackageInfo info{ 1, product, version, std::string(plat) };
        const auto built = pkg::Package::build((out), info, compiled.program->dump(), {}, (payload));
        if (!built)
        {
            if (why)
            {
                *why = built.error().message;
            }

            return {};
        }

        Published published;
        published.pkg = readAll(out);
        published.sha = ::updraft::base::Crypto::sha256Hex(published.pkg);
        published.asset = ::updraft::test::TextOps::args(std::string("acme-%1-%2.upkg"), { version, plat });
        published.path = out;

        return published;
    }

    std::string product = "acme-app"; // what makePackage, publish and setPolicy are about
    std::string
        sectionExtra; // makePackage: UDS lines after the payload, e.g. "  Sleep 300\n" to make an install take a while
    bool allowDowngrade = false;                // publish with "downgrade_allowed": true
    bool noUndo = false;                        // publish with "undo_allowed": false
    std::string manifestName = "manifest.json"; // publish calls it so on GitHub
    std::string notes;                          // publish with "notes_md"
    std::string staticRoot; // non-empty: everything published is also written there in the static-host layout

    // Writes one asset into the static layout (through the same writer `release create --to dir:` uses).
    void mirror(const std::string& tag, const std::string& name, const std::string& bytes)
    {
        if (staticRoot.empty())
        {
            return;
        }

        const std::string tmp = root + "/mirror-tmp-" + name;

        writeFile(tmp, bytes);

        std::string err;

        if (std::string text; !StaticLayout::writeRelease(staticRoot, "acme-app", tag, { { name, tmp } }, &text))
        {
            ::updraft::test::Log::fatal("mirror: %s", text.c_str());
        }

        ::updraft::test::File::remove(tmp);
    }

    int forceAfterHours = -1; // setPolicy: the stable channel's "force_after_hours"
    int rolloutPct = 100;     // setPolicy: the stable channel's rollout
    std::string channelExtra; // setPolicy: raw JSON members appended to the channel, e.g. ,"install_at":"..."
    std::string productExtra; // setPolicy: raw JSON members appended to the product
    std::string topExtra;     // keys of the policy itself, each with its comma
    int policyFormat = 0;     // setPolicy: written as "format" when not 0

    // `tamperSha`: publish a manifest whose hash does not match the uploaded bytes.
    void publish(const std::string& version, const Published& p, bool tamperSha = false,
                 const std::string& approveWith = {})
    {
        const std::string manifest = ::updraft::test::TextOps::args(
            ::updraft::base::Text::qtArg(
                ::updraft::test::TextOps::args(R"({"product":")" + product +
                                                   std::string(R"(","version":"%1","released":"2026-12-01T10:00:00Z",%6
 "artifacts":[{"platform":"%2","asset":"%3","size":%4,"sha256":"%5"}]})"),
                                               { version, host(), p.asset }),
                std::to_string(p.pkg.size())),
            {
                tamperSha ? std::string(64, '0') : p.sha,
                std::string(allowDowngrade ? std::string(R"("downgrade_allowed":true,)") : std::string()) +
                    (noUndo ? std::string(R"("undo_allowed":false,)") : std::string()) +
                    (notes.empty()
                         ? std::string()
                         : ::updraft::base::Text::qtArg(
                               std::string("\"notes_md\":%1,"),
                               ::updraft::test::TextOps::mid(
                                   std::string(::updraft::base::Json(::updraft::test::JsonOps::array({ notes })).dump()),
                                   1)
                                   .substr(
                                       0,
                                       ::updraft::test::TextOps::mid(
                                           std::string(
                                               ::updraft::base::Json(::updraft::test::JsonOps::array({ notes })).dump()),
                                           1)
                                               .size() -
                                           1)))
            });
        const std::string tag = "v" + version;

        manifests[version] = manifest;
        pkgAssetId[version] = gh.addAsset("acme", "app", tag, p.asset, p.pkg);
        gh.addAsset("acme", "app", tag, manifestName, manifest);
        gh.addAsset(
            "acme", "app", tag, manifestName + ".sig",
            std::string(Signatures::file(DocumentKind::Release, std::string_view(manifest),
                                         std::string_view(approveWith.empty() ? keys.secretKey : approveWith))));
        mirror(tag, p.asset, p.pkg);
        mirror(tag, "manifest.json", manifest);
        mirror(tag, "manifest.json.sig",
               std::string(Signatures::file(DocumentKind::Release, std::string_view(manifest),
                                            std::string_view(approveWith.empty() ? keys.secretKey : approveWith))));
    }

    // Like publish(), plus a delta from `fromVersion`. `uploaded` are the bytes served for the asset (differs from the
    // file the manifest hashes when a test wants a damaged download).
    bool publishWithDelta(const std::string& version, const Published& p, const std::string& fromVersion,
                          const std::string& deltaFile, const std::string& uploaded = {})
    {
        const std::string delta = readAll(deltaFile);

        if (delta.empty())
        {
            return false;
        }

        const std::string deltaAsset =
            ::updraft::test::TextOps::args(std::string("acme-%1-from-%2.udelta"), { version, fromVersion });
        const std::string manifest = ::updraft::base::Text::qtArg(
            ::updraft::base::Text::qtArg(
                ::updraft::test::TextOps::args(
                    ::updraft::base::Text::qtArg(
                        ::updraft::test::TextOps::args(
                            std::string(R"({"product":"acme-app","version":"%1","released":"2026-12-01T10:00:00Z",
 "artifacts":[{"platform":"%2","asset":"%3","size":%4,"sha256":"%5",
   "delta_from":[{"version":"%6","asset":"%7","size":%8,"sha256":"%9"}]}]})"),
                            { version, host(), p.asset }),
                        std::to_string(p.pkg.size())),
                    { p.sha, fromVersion, deltaAsset }),
                std::to_string(delta.size())),
            ::updraft::base::Crypto::sha256Hex(delta));
        const std::string tag = "v" + version;

        pkgAssetId[version] = gh.addAsset("acme", "app", tag, p.asset, p.pkg);
        deltaAssetId[version] = gh.addAsset("acme", "app", tag, deltaAsset, uploaded.empty() ? delta : uploaded);
        gh.addAsset("acme", "app", tag, "manifest.json", manifest);
        gh.addAsset("acme", "app", tag, "manifest.json.sig",
                    std::string(Signatures::file(DocumentKind::Release, std::string_view(manifest),
                                                 std::string_view(keys.secretKey))));
        mirror(tag, p.asset, p.pkg);
        mirror(tag, deltaAsset, uploaded.empty() ? delta : uploaded);
        mirror(tag, "manifest.json", manifest);
        mirror(tag, "manifest.json.sig",
               std::string(Signatures::file(DocumentKind::Release, std::string_view(manifest),
                                            std::string_view(keys.secretKey))));
        return true;
    }

    void setPolicy(std::int64_t serial, const std::string& stable, const std::string& previous = {},
                   const std::vector<std::string>& recalled = {}, const std::string& approveWith = {})
    {
        std::string rec;

        for (const std::string& r : recalled)
        {
            rec += (rec.empty() ? "" : ",") + ::updraft::base::Text::qtArg(std::string("\"%1\""), r);
        }

        const std::string extra =
            (previous.empty() ? std::string()
                              : ::updraft::base::Text::qtArg(std::string(",\"previous\":\"%1\""), previous)) +
            (forceAfterHours < 0 ? std::string()
                                 : ::updraft::base::Text::qtArg(std::string(",\"force_after_hours\":%1"),
                                                                std::to_string(forceAfterHours))) +
            channelExtra;
        const std::string policy = ::updraft::test::TextOps::args(
            ::updraft::base::Text::qtArg(
                ::updraft::test::TextOps::args(
                    ::updraft::base::Text::qtArg(
                        R"({"serial":%1,%6"products":{")" + product +
                            std::string(
                                R"(":{"channels":{"stable":{"version":"%2","rollout_pct":%5%3}},"recalled":[%4]%7}}})"),
                        std::to_string(serial)),
                    { stable, extra, rec }),
                std::to_string(rolloutPct)),
            {
                (policyFormat ? ::updraft::base::Text::qtArg(std::string("\"format\":%1,"), std::to_string(policyFormat))
                              : std::string()) +
                    topExtra,
                productExtra.empty() ? std::string() : "," + productExtra
            });

        gh.setFile("acme", "policy", "channels.json", policy);
        gh.setFile("acme", "policy", "channels.json.sig",
                   std::string(Signatures::file(DocumentKind::Policy, std::string_view(policy),
                                                std::string_view(approveWith.empty() ? keys.secretKey : approveWith))));
        publishTrust();

        if (!staticRoot.empty())
        {
            writeFile(staticRoot + "/channels.json", policy);
            writeFile(
                staticRoot + "/channels.json.sig",
                std::string(Signatures::file(DocumentKind::Policy, std::string_view(policy),
                                             std::string_view(approveWith.empty() ? keys.secretKey : approveWith))));
        }
    }

    AgentConfig config(const std::vector<std::string>& health = {}) const
    {
        AgentConfig config;
        config.stateDir = state;
        config.scope = Scope::User;
        config.policyRepo = RepoRef::parse("acme/policy");
        config.rootCertificate = fleet.root.front().der();
        config.machineId = "machine-1";
        config.platform = host();
        config.github.apiBase = gh.baseUrl().toString();
        config.github.token = "tok";
        config.startupDelayMs = 3'600'000; // tests drive checks explicitly
        config.checkIntervalMinutes = 600;
        config.log.level = "info"; // tests read all of it
        config.system = uds::SystemContext::sandbox((root + "/sys"));
        config.system.home = (root + "/home");
        ProductConfig productConfig;
        productConfig.name = "acme-app";
        productConfig.repo = RepoRef::parse("acme/app");

        for (const std::string& h : health)
        {
            productConfig.healthCheck.push_back(h);
        }

        config.products.push_back(productConfig);
        config.ipcName =
            ::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("updraft-test-%1-%2"),
                                                                      std::to_string(::updraft::test::Sys::pid())),
                                         std::to_string(reinterpret_cast<std::uintptr_t>(this) & 0xffff));

        if (!ipc::ServerCheck::nameProblem(config.ipcName).empty())
        {
            config.ipcName = root + "/ipc"; // a bare name would be in a shared /tmp
        }

        return config;
    }

    // What a machine with this config is called in reports.
    static std::string machineHash(const AgentConfig& c)
    {
        return MachineKey::idFor(Trust::rootKeyIn(c.rootCertificate), c.machineId);
    }

    // The last serial of the fixture's publisher that the machine accepted, 0 = none yet.
    std::int64_t lastSerial(StateDb& db) const
    {
        const auto parsed = ::updraft::base::Json::parse(db.setting("command.serials"));

        return parsed ? (*parsed)[publisher.id()].asInt(0) : 0;
    }

    std::string installed(StateDb& db, const std::string& of = "acme-app") const
    {
        return db.product(of).value_or(ProductRecord{}).installedVersion;
    }

    std::string instDir() const { return root + "/home/acme"; }
};

} // namespace agenttest

using namespace agenttest;
