#pragma once
// (shared fixture) M4 exit criteria: publish v1 -> v2 on a fake GitHub, the agent upgrades; recall in the policy -> it downgrades to
// v1 from its package cache; plus the failure modes that matter (bad signatures, replayed policy, corrupt
// packages, failing health checks, crashes mid-install) and the IPC surface.
#include "../support/FakeGitHub.h"
#include "../support/StaticHost.h"
#include "../support/TestUtil.h"
#include "updraft/agent/AgentService.h"
#include "updraft/agent/ReportFacts.h"
#ifndef UPDRAFT_GUI_TEST_NETWORK // a GUI suite includes tests/gui/support/GuiTestNetwork.h first
#include "../support/TestNetwork.h"
#endif
#include "updraft/agent/ServiceUnit.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/ipc/ServerCheck.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Signatures.h"
#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/StateJournalSink.h"

#include "Operators.h"
#include "Test.h"
#include "TestCatalogue.h"
#include "Files.h"
#include "JsonOps.h"
#include "TextOps.h"
#include "Utility.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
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

struct Published
{
    std::string pkg;
    std::string sha;
    std::string asset;
    std::string path; // the .upkg on disk
};

class Fixture
{
public:
    test::FakeGitHub gh;
    ::updraft::test::Operator publisher =
        ::updraft::test::Operator::everything("Pat"); // signs whatever a test does not give another key for
    ::updraft::base::Crypto::KeyPair& keys = publisher.pair;
    ::updraft::test::TestFleet fleet = makeFleet(publisher);
    ::updraft::test::TempDir dir;
    std::string root, state;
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
        auto f = ::updraft::test::Operators::fleet({ &p }, {},
                                                   ::updraft::base::Time::parseIso("2026-12-01T00:00:00Z").value(),
                                                   3000 * ::updraft::test::TestFleet::kDay);

        for (const char* right : { Right::kRelease, Right::kPolicy, Right::kSoftware, Right::kGrant })
        {
            f.account(p.id()).may.push_back(right);
        }

        return f;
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

    // ---- the catalogue; each change is published at once ----
    test::TestCatalogue software;
    Catalog& catalog = software.catalog;

    // Offers a package, or changes it: `change` gets the entry before it is signed. The number of its grant rises each time.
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
    }

    static std::string host() { return ::updraft::base::Platform::currentPlatformId(); }

    // Builds a package for `version`; `files` become the payload below bin/.
    Published makePackage(const std::string& version, const std::map<std::string, std::string>& files, std::string* why,
                          const std::string& platform = {})
    {
        const std::string payload = root + "/payload-" + version;

        for (auto it = files.cbegin(); it != files.cend(); ++it)
        {
            if (!writeFile(payload + "/bin/" + it->first, it->second))
            {
                if (why)
                {
                    *why = "cannot write payload";
                }

                return {};
            }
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
        const auto r = uds::compileSource("acme.uds", src, co);

        if (!r.ok())
        {
            if (why)
            {
                *why = (r.diagnostics.empty() ? std::string() : r.diagnostics.front().toString());
            }

            return {};
        }

        const std::string out =
            root + "/acme-" + version + (platform.empty() ? std::string() : "-" + platform) + ".upkg";

        pkg::PackageInfo info{ 1, product, version, std::string(plat) };
        const auto b = pkg::Package::build((out), info, r.program->dump(), {}, (payload));
        if (!b)
        {
            if (why)
            {
                *why = b.error().message;
            }

            return {};
        }

        Published p;
        p.pkg = readAll(out);
        p.sha = ::updraft::base::Crypto::sha256Hex(p.pkg);
        p.asset = ::updraft::test::TextOps::args(std::string("acme-%1-%2.upkg"), { version, plat });
        p.path = out;
        return p;
    }

    std::string product = "acme-app"; // what makePackage, publish and setPolicy are about
    std::string
        sectionExtra; // makePackage: UDS lines after the payload, e.g. "  Sleep 300\n" to make an install take a while
    bool allowDowngrade = false; // publish with "downgrade_allowed": true
    bool noUndo = false;         // publish with "undo_allowed": false
    std::string notes;           // publish with "notes_md"
    std::string staticRoot;      // non-empty: everything published is also written there in the static-host layout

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

        if (std::string e; !StaticLayout::writeRelease(staticRoot, "acme-app", tag, { { name, tmp } }, &e))
        {
            ::updraft::test::Log::fatal("mirror: %s", e.c_str());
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
        gh.addAsset("acme", "app", tag, "manifest.json", manifest);
        gh.addAsset(
            "acme", "app", tag, "manifest.json.sig",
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
        AgentConfig c;
        c.stateDir = state;
        c.scope = Scope::User;
        c.policyRepo = RepoRef::parse("acme/policy");
        c.rootCertificate = fleet.root.front().der();
        c.machineId = "machine-1";
        c.platform = host();
        c.github.apiBase = gh.baseUrl().toString();
        c.github.token = "tok";
        c.startupDelayMs = 3'600'000; // tests drive checks explicitly
        c.checkIntervalMinutes = 600;
        c.log.level = "info"; // tests read all of it
        c.system = uds::SystemContext::sandbox((root + "/sys"));
        c.system.home = (root + "/home");
        ProductConfig p;
        p.name = "acme-app";
        p.repo = RepoRef::parse("acme/app");

        for (const std::string& h : health)
        {
            p.healthCheck.push_back(h);
        }

        c.products.push_back(p);
        c.ipcName =
            ::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("updraft-test-%1-%2"),
                                                                      std::to_string(::updraft::test::Sys::pid())),
                                         std::to_string(reinterpret_cast<std::uintptr_t>(this) & 0xffff));

        if (!ipc::ServerCheck::nameProblem(c.ipcName).empty())
        {
            c.ipcName = root + "/ipc"; // a bare name would be in a shared /tmp
        }

        return c;
    }

    // What a machine with this config is called in reports.
    static std::string machineHash(const AgentConfig& c)
    {
        return MachineKey::idFor(Trust::rootKeyIn(c.rootCertificate), c.machineId);
    }

    // The last serial of the fixture's publisher that the machine accepted, 0 = none yet.
    std::int64_t lastSerial(StateDb& db) const
    {
        const auto o = ::updraft::base::Json::parse(db.setting("command.serials"));
        return o ? (*o)[publisher.id()].asInt(0) : 0;
    }

    std::string installed(StateDb& db, const std::string& of = "acme-app") const
    {
        return db.product(of).value_or(ProductRecord{}).installedVersion;
    }

    std::string instDir() const { return root + "/home/acme"; }
};

// An AgentEngine (or AgentService) on a network stack of its own, as the apps give them one (TestNetwork: curl on
// the suite's loop, or the Qt loop in a Qt suite); the stack is built first and goes last.
class TestService : private updraft::test::TestNetwork, public updraft::agent::AgentService
{
public:
    explicit TestService(updraft::agent::AgentConfig config, updraft::manage::Machine::Make machine = {})
        : TestNetwork(config),
          AgentService(std::move(config), updraft::agent::ServiceIo
          {
              reactor(),
              http(),
              {},
              {},
              std::move(machine)
          })
    {}
};

class TestEngine : private updraft::test::TestNetwork, public updraft::agent::AgentEngine
{
public:
    explicit TestEngine(updraft::agent::AgentConfig config)
        : TestNetwork(config),
          AgentEngine(std::move(config), updraft::agent::AgentIo
          {
              http(),
              scheduler(),
              {}
          })
    {}

    using AgentEngine::log;
    using AgentEngine::record;
};

// The engine's events in order, as {name, params}.
struct EngineEvent
{
    std::string name;
    updraft::base::Json params;
};

class EventSpy : public std::vector<EngineEvent>
{
public:
    explicit EventSpy(AgentEngine& e)
        : m_e(e)
    {
        m_id = e.addEventListener(
            [this](const std::string& name, const updraft::base::Json& p)
            {
                push_back({ name, p });
            });
    }

    ~EventSpy() { m_e.removeListener(m_id); }

    EventSpy(const EventSpy&) = delete;
    EventSpy& operator=(const EventSpy&) = delete;

    bool contains(const std::string& name) const
    {
        return std::any_of(begin(), end(),
                           [&](const EngineEvent& a)
                           {
                               return a.name == name;
                           });
    }

private:
    AgentEngine& m_e;
    int m_id = 0;
};

// Asks for a check and runs the loop until the engine goes idle.
bool runUntilIdle(AgentEngine& e, int timeoutMs = 30000)
{
    bool idle = false;
    const int id = e.addIdleListener(
        [&]
        {
            idle = true;
        });
    e.checkNow();
    (void)updraft::test::Wait::waitFor(
        [&]
        {
            return idle;
        },
        timeoutMs);
    e.removeListener(id);
    return idle || !e.busy();
}

} // namespace agenttest

using namespace agenttest;
