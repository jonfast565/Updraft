#include "support/Rows.h"
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/model/InstallerSpec.h"
#include "updraft/model/Manifest.h"

#include <string>
#include <utility>
#include <vector>

using namespace updraft;

// Manifest parsing with the Qt error type these tests compare against.
static std::optional<Manifest> parseM(const std::string& json, std::string* err = nullptr)
{
    std::string why;
    auto manifest = Manifest::fromJson(std::string_view(json.c_str(), size_t(json.size())), &why);

    if (err)
    {
        *err = why;
    }

    return manifest;
}

static const char* kSha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

static std::string manifestJson(const std::string& artifacts, const std::string& extra = {})
{
    return ::updraft::base::Text::qtArg(
        ::updraft::base::Text::qtArg(
            std::string(R"({"product":"acme-app","version":"1.4.2","released":"2026-12-01T10:00:00Z",
        "min_agent":"1.0.0","notes_md":"Fixes","upgrade_from":">=1.0.0","downgrade_allowed":false%2,
        "artifacts":[%1]})"),
            artifacts),
        extra);
}

static std::string artifact(const std::string& platform, const std::string& asset = {}, const std::string& sha = kSha,
                            int size = 123)
{
    return ::updraft::base::Text::qtArg(
        ::updraft::base::Text::qtArg(
            ::updraft::base::Text::qtArg(
                ::updraft::base::Text::qtArg(std::string(R"({"platform":"%1","asset":"%2","size":%3,"sha256":"%4"})"),
                                             platform),
                asset.empty() ? "acme-" + platform + ".upkg" : asset),
            std::to_string(size)),
        sha);
}

// Test JSON is written with single quotes so it reads cleanly inside C++ strings.
static std::string q(const char* text)
{
    return ::updraft::base::Text::replaceAll(std::string(text), std::string(1, '\''), std::string(1, '"'));
}

static std::string minimalManifest()
{
    return std::string(
               "{\"product\":\"a\",\"version\":\"1.0.0\",\"artifacts\":[{\"platform\":\"macos-arm64\",\"asset\":\"a.upkg\",\"size\":1,\"sha256\":\"") +
           kSha + "\"}]}";
}

static std::string external(const std::string& artifactFields, const std::string& installer)
{
    return manifestJson(::updraft::base::Text::qtArg(
        ::updraft::base::Text::qtArg(
            ::updraft::base::Text::qtArg(q("{'platform':'windows-x64',%1,'size':900,'sha256':'%2','installer':%3}"),
                                         artifactFields),
            kSha),
        installer));
}

class TstManifest
{
public:
    void parsesValid()
    {
        std::string err;
        const auto parsed = parseM(manifestJson(artifact("windows-x64") + "," + artifact("macos-arm64")), &err);

        REQUIRE_MESSAGE(parsed, (err).c_str());
        UPDRAFT_COMPARE(parsed->product, std::string("acme-app"));
        UPDRAFT_COMPARE(parsed->version.toString(), std::string("1.4.2"));
        UPDRAFT_COMPARE(*parsed->released, *base::Time::parseIso("2026-12-01T10:00:00Z"));
        UPDRAFT_COMPARE(parsed->minAgent->toString(), std::string("1.0.0"));
        REQUIRE(!parsed->downgradeAllowed);
        REQUIRE(parsed->upgradeFrom.contains(*base::Version::parse("1.2.0")));
        REQUIRE(!parsed->upgradeFrom.contains(*base::Version::parse("0.9.0")));
        UPDRAFT_COMPARE(parsed->artifacts.size(), size_t(2));
        REQUIRE(parsed->artifactFor("macos-arm64"));
        REQUIRE(!parsed->artifactFor("linux-x64"));
    }

    void vendorInstallersAreHostedOrPinned()
    {
        std::string err;
        const auto hosted = parseM(external(q("'asset':'qt-setup.exe'"), q("{'type':'inno'}")), &err);

        REQUIRE_MESSAGE(hosted, (err).c_str());
        REQUIRE(hosted->artifacts[0].external());
        UPDRAFT_COMPARE(hosted->artifacts[0].installer->type, InstallerSpec::Type::Inno);
        UPDRAFT_COMPARE(hosted->artifacts[0].installer->successCodes, std::vector<int>{ 0 });
        UPDRAFT_COMPARE(hosted->artifacts[0].installer->timeoutMinutes, 60);

        const auto pinned = parseM(
            external(q("'url':'https://download.qt.io/official_releases/online_installers/qt-online-installer.exe'"),
                     q("{'type':'qtifw','args':['--accept-licenses','--root','{root}'],'root':'C:/Qt'}")),
            &err);

        REQUIRE_MESSAGE(pinned, (err).c_str());
        REQUIRE(pinned->artifacts[0].asset.empty());
        UPDRAFT_COMPARE(pinned->artifacts[0].installer->args,
                        (std::vector<std::string>{ "--accept-licenses", "--root", "{root}" }));

        const auto msi = parseM(external(q("'asset':'a.msi'"), q("{'type':'msi'}")), &err);

        UPDRAFT_COMPARE(msi->artifacts[0].installer->rebootCodes,
                        (std::vector<int>{ 3010, 1641 })); // msiexec's own restart codes
    }

    void vendorInstallerDescriptionsAreStrict()
    {
        const std::vector<std::pair<std::string, std::string>> bad =
        {
            {
                q("'asset':'a.exe'"),
                q("{'type':'wizard'}")
            },                 // unknown type
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','args':'/S'}")
            },       // a shell string, not a list
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','args':['/S',3]}")
            },   // non-string argument
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','args':['{evil}']}")
            }, // unknown placeholder
            {
                q("'asset':'a.msi'"),
                q("{'type':'msi','args':['/qn']}")
            },     // msi needs {file}
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','success_codes':[]}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','success_codes':[0],'reboot_codes':[0]}")
            }, // both success and reboot
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','success_codes':[-1]}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','attended':'yes'}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','uninstall':{}}")
            }, // needs the vendor's uninstaller
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','uninstall':{'program':'../x'}}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','uninstall':{'program':'/x','args':['{bogus}']}}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'msi','uninstall':{'program':'/x'}}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'msi','uninstall':{'args':['/x']}}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','timeout_min':0}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','timeout_min':100000}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','root':'../etc'}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','signer':{}}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','license':{'name':''}}")
            },
            {
                q("'asset':'a.exe'"),
                q("{'type':'nsis','license':{'name':'GPL','text_url':'http://x.org/l'}}")
            }, // plain http
            {
                q("'url':'http://vendor.example/a.exe'"),
                q("{'type':'nsis'}")
            },            // plain http
            {
                q("'url':'https://user:pw@vendor.example/a.exe'"),
                q("{'type':'nsis'}")
            },   // credentials in the address
            {
                q("'url':'https://vendor.example/a.exe#frag'"),
                q("{'type':'nsis'}")
            },
            {
                q("'url':'file:///etc/passwd'"),
                q("{'type':'nsis'}")
            },
            {
                q("'asset':'a.exe','url':'https://vendor.example/a.exe'"),
                q("{'type':'nsis'}")
            }, // both
            {
                q("'asset':''"),
                q("{'type':'nsis'}")
            },                                           // neither
        };

        for (const auto& [fields, installer] : bad)
        {
            std::string err;

            REQUIRE_MESSAGE(!parseM(external(fields, installer), &err), (fields + " " + installer).c_str());
            REQUIRE(!err.empty());
        }

        // a package may not name a url, and a vendor installer has no deltas
        REQUIRE(
            !parseM(manifestJson(q("{'platform':'x','asset':'a.upkg','url':'https://v.example/a','size':1,'sha256':'") +
                                 std::string(kSha) + q("'}"))));
        REQUIRE(!parseM(external(q("'asset':'a.exe','delta_from':[{'version':'1.0.0','asset':'d','size':1,'sha256':'") +
                                     std::string(kSha) + q("'}]"),
                                 q("{'type':'nsis'}"))));
    }

    void aDiskImageNamesNoProgram()
    {
        const auto dmg = [](const std::string& platform, const std::string& installer)
        {
            return manifestJson(q(("{'platform':'" + platform + "','asset':'a.dmg','size':1,'sha256':'" + kSha +
                                   "','installer':" + installer + "}")
                                      .c_str()));
        };

        std::string err;
        const auto parsed = parseM(
            dmg("macos-arm64",
                "{'type':'dmg','timeout_min':10,'signer':{'team_id':'ABCDE12345'},'license':{'name':'GPL-2.0'}}"),
            &err);

        REQUIRE_MESSAGE(parsed, err.c_str());

        const InstallerSpec& spec = *parsed->artifacts[0].installer;

        UPDRAFT_COMPARE(spec.type, InstallerSpec::Type::Dmg);

        const auto again = InstallerSpec::fromJson(spec.toJson(), &err);

        REQUIRE_MESSAGE(again, err.c_str());
        UPDRAFT_COMPARE(again->toJson(), spec.toJson());

        for (const char* extra :
        {
            "'args':['{file}']", "'success_codes':[0]", "'reboot_codes':[1]", "'root':'/x'",
            "'uninstall':{'program':'/x'}", "'attended':true"
        })
        {
            REQUIRE_MESSAGE(!parseM(dmg("macos-arm64", std::string("{'type':'dmg',") + extra + "}"), &err), extra);
            REQUIRE_MESSAGE(::updraft::base::Text::contains(err, "a dmg takes no"), err.c_str());
        }

        for (const char* platform : { "windows-x64", "linux-x64", "macosx-ppc" })
        {
            REQUIRE_MESSAGE(!parseM(dmg(platform, "{'type':'dmg'}"), &err), platform);
        }
    }

    void installerSpecRoundTrips()
    {
        std::string err;
        const auto spec = InstallerSpec::fromJson(
            *base::Json::parse(q(
                "{'type':'qtifw','args':['--root','{root}'],'success_codes':[0,1],'reboot_codes':[3010],'timeout_min':240,"
                "            'root':'/opt/Qt','uninstall':{'program':'{root}/MaintenanceTool','args':['purge','-c']},'signer':{'subject':'The Qt Company Ltd.','team_id':'X1'},'license':{'name':'LGPL-3.0','text_url':'https://www.gnu.org/licenses/lgpl-3.0.txt'}}")),
            &err);

        REQUIRE_MESSAGE(spec, err.c_str());

        const auto again = InstallerSpec::fromJson(spec->toJson(), &err);

        REQUIRE_MESSAGE(again, err.c_str());
        UPDRAFT_COMPARE(again->toJson(), spec->toJson());
        UPDRAFT_COMPARE(again->signer->teamId, std::string("X1"));
        UPDRAFT_COMPARE(again->uninstall->program, std::string("{root}/MaintenanceTool"));
        UPDRAFT_COMPARE(again->uninstall->args, (std::vector<std::string>{ "purge", "-c" }));
        UPDRAFT_COMPARE(again->license->name, std::string("LGPL-3.0"));
    }

    void downgradesAreOptIn()
    {
        const std::string minimal = minimalManifest();
        const auto parsed = parseM(minimal);

        REQUIRE(parsed);
        REQUIRE_MESSAGE(!parsed->downgradeAllowed, "a manifest that says nothing does not allow manual downgrades");
        REQUIRE_MESSAGE(parsed->undoAllowed, "a manifest that says nothing may be undone within the agent's window");

        std::string noUndo = minimal;
        noUndo = ::updraft::base::Text::replaceAll(noUndo, "{", "{\"undo_allowed\":false,");
        const auto otherParsed = parseM(noUndo);

        REQUIRE(otherParsed);
        REQUIRE(!otherParsed->undoAllowed);
    }

    void refuses_data()
    {
        ::updraft::test::Rows::column("json");
        ::updraft::test::Rows::newRow("not json") << static_cast<std::string>(std::string("{nope"));
        ::updraft::test::Rows::newRow("no artifacts") << static_cast<std::string>(manifestJson(""));
        ::updraft::test::Rows::newRow("bad sha")
            << static_cast<std::string>(manifestJson(artifact("linux-x64", {}, "xyz")));
        ::updraft::test::Rows::newRow("zero size")
            << static_cast<std::string>(manifestJson(artifact("linux-x64", {}, kSha, 0)));
        ::updraft::test::Rows::newRow("path traversal")
            << static_cast<std::string>(manifestJson(artifact("linux-x64", "../evil.upkg")));
        ::updraft::test::Rows::newRow("duplicate platform")
            << static_cast<std::string>(manifestJson(artifact("linux-x64") + "," + artifact("linux-x64")));
        ::updraft::test::Rows::newRow("bad version")
            << static_cast<std::string>(std::string(R"({"product":"a","version":"1.0","artifacts":[]})"));
        ::updraft::test::Rows::newRow("fractional size") << static_cast<std::string>(
            manifestJson(::updraft::base::Text::replaceAll(artifact("linux-x64"), "\"size\":123", "\"size\":1.5")));
        ::updraft::test::Rows::newRow("bad released") << static_cast<std::string>(
            std::string(R"({"product":"a","version":"1.0.0","released":"December","artifacts":[]})"));
        ::updraft::test::Rows::newRow("bad range")
            << static_cast<std::string>(manifestJson(artifact("linux-x64"), R"(,"upgrade_from":">=x")"));
    }

    void refuses()
    {
        UPDRAFT_FETCH(std::string, json);

        std::string err;

        REQUIRE(!parseM(json, &err));
        REQUIRE(!err.empty());
    }
};

UPDRAFT_CASE(TstManifest, parsesValid)
UPDRAFT_CASE(TstManifest, vendorInstallersAreHostedOrPinned)
UPDRAFT_CASE(TstManifest, vendorInstallerDescriptionsAreStrict)
UPDRAFT_CASE(TstManifest, aDiskImageNamesNoProgram)
UPDRAFT_CASE(TstManifest, installerSpecRoundTrips)
UPDRAFT_CASE(TstManifest, downgradesAreOptIn)
UPDRAFT_DATA_CASE(TstManifest, refuses)
