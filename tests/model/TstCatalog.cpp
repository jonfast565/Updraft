// The catalogue and its grants: what a fleet offers, and who let it in.
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/certs/RenewalRound.h"
#include "updraft/certs/TrustEditor.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"
#include "updraft/model/GrantNumbers.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/SoftwareOffer.h"

#include <functional>

using namespace updraft;
using base::Json;
using test::TestFleet;

class TstCatalog
{
public:
    struct World
    {
        TestFleet f;
        std::string pat = f.person("pat", { "grant" }, "Pat from IT");
        std::string server = f.service("server", { "policy", "software" });

        Catalog::Package package(const std::string& id, const std::string& secret, std::int64_t number = 1) const
        {
            Catalog::Package currentPackage;
            currentPackage.id = id;
            currentPackage.name = "The " + id;
            Grant grant;
            grant.package = id;
            grant.number = number;
            grant.issued = f.start;
            grant.kind = Grant::Kind::Release;
            currentPackage.grant = grant.dump();
            currentPackage.grantSignatures = Signatures::file(DocumentKind::Grant, currentPackage.grant, secret);

            return currentPackage;
        }

        Catalog catalog(std::vector<Catalog::Package> packages) const
        {
            Catalog currentCatalog;
            currentCatalog.serial = 1;
            currentCatalog.issued = f.start;

            currentCatalog.categories =
            {
                {
                    "browsers",
                    "Browsers",
                    ""
                },
                {
                    "beta",
                    "Beta",
                    "browsers"
                }
            };

            currentCatalog.packages = std::move(packages);
            return currentCatalog;
        }
    };

    static std::string grantProblem(const std::string& rest)
    {
        std::string why;
        const auto grant = Grant::parse(
            R"({"format":1,"package":"app","number":2,"issued":"2026-12-24T00:00:00Z",)" + rest + "}", &why);

        CHECK((grant || !why.empty()));
        return why;
    }

    void whatAGrantCanSay()
    {
        CHECK_EQ(grantProblem(R"("release":{})"), "");
        CHECK_EQ(grantProblem(
                     R"("release":{"repo":"acme/app","vendor":{"hosts":["dl.example.org"],"licenses":["EULA 2"]}})"),
                 "");
        CHECK_EQ(grantProblem(R"("system":{"apt":"firefox-esr","winget":"Mozilla.Firefox"})"), "");
        CHECK_EQ(grantProblem(R"("withdrawn":true)"), "");
        CHECK_EQ(grantProblem(R"("withdrawn":false)"), "withdrawn is not valid");
        CHECK_EQ(grantProblem(R"("withdrawn":true,"release":{})"),
                 "a grant is for a release or a system package, or withdraws one");
        CHECK_EQ(grantProblem(R"("system":{})"), "system must name a package for a package manager");
        CHECK_EQ(grantProblem(R"("system":{"pip":"x"})"), "system names an unknown package manager");

        // what reaches a package manager is never an option, and never means "remove this"
        for (const char* name : { "--force", "-y", "bash-", "a b", "a;b", "$(x)", "" })
        {
            const std::string system = "\"system\":{\"apt\":\"" + std::string(name) +
                                       "\"}"; // not in the macro: MSVC can't read a raw string there

            CHECK_EQ(grantProblem(system), "the package's name for apt is not valid");
        }

        CHECK_EQ(grantProblem(R"("release":{"vendor":{"hosts":["DL.example.org"]}})"), "vendor: hosts is not valid");
        CHECK_EQ(grantProblem(R"("release":{"vendor":{"hosts":["https://dl.example.org"]}})"),
                 "vendor: hosts is not valid");
        CHECK_EQ(grantProblem(R"("release":{"command":"x"})"), "release has an unknown member 'command'");

        for (const char* id : { "", ".", "..", "a/b", "../a", "a..b", "a b", "-a" })
        {
            CHECK(!Grant::validId(id));
        }

        std::string why;

        const Grant grant
        {
            "app",
            7,
            TestFleet().start,
            Grant::Kind::System,
            {},
            {},
            {
                { "apt", "firefox-esr" }
            }
        };

        const auto same = Grant::parse(grant.dump(), &why);

        REQUIRE_MESSAGE(same, why);
        CHECK((same->dump() == grant.dump() && same->systemName("apt") == "firefox-esr" &&
               same->systemName("brew").empty()));
    }

    void whoLetItIn()
    {
        World world;
        const Trust trust = world.f.trust();
        const auto now = base::Time::now();
        std::string why;

        CHECK(Catalog::grantOf(world.package("app", world.pat), trust, "aa", now, &why));

        // the server signs the catalogue, and can never let anything in itself
        CHECK(!Catalog::grantOf(world.package("app", world.server), trust, "aa", now, &why));
        CHECK_EQ(why, "server may not approve this: it needs the right 'grant'");

        auto moved = world.package("app", world.pat);
        moved.id = "other"; // a grant for one package put on another

        CHECK(!Catalog::grantOf(moved, trust, "aa", now, &why));
        CHECK_EQ(why, "its grant is for app");
        CHECK_EQ(world.catalog({ moved }).problem(), "other: its grant is for app");

        auto changed = world.package("app", world.pat);
        changed.grant = Grant
        {
            "app",
            2,
            world.f.start,
            Grant::Kind::Release,
            {},
            Grant::Vendor
            {
                { "evil.example" },
                {}
            },
            {}
        }.dump();

        CHECK(!Catalog::grantOf(changed, trust, "aa", now, &why));

        // signed as something else by the same person
        auto other = world.package("app", world.pat);
        other.grantSignatures = Signatures::file(DocumentKind::Release, other.grant, world.pat);

        CHECK(!Catalog::grantOf(other, trust, "aa", now, &why));
    }

    void aPersonForSomeMachines()
    {
        World world;
        world.f.account("pat").allMachines = false;
        world.f.account("pat").machines = { "aabb" };
        const Trust trust = world.f.trust();
        std::string why;
        const auto package = world.package("app", world.pat);

        CHECK(Catalog::grantOf(package, trust, "aabb", base::Time::now(), &why));
        CHECK(!Catalog::grantOf(package, trust, "ccdd", base::Time::now(), &why));
        CHECK_EQ(why, "Pat from IT may not approve for this machine");
        CHECK(Catalog::grantOf(package, trust, "", base::Time::now(), &why)); // whoever publishes it
    }

    // What was let in stays in when the certificate that signed it is renewed, and nothing else that was signed with
    // it.
    void aGrantOutlivesItsCertificate()
    {
        World world;
        const auto package = world.package("app", world.pat);
        const auto late = world.package("late", world.pat);
        std::string why;
        auto editor =
            certs::TrustEditor::open(*certs::Issuer::with(world.f.root.front(), world.f.rootPair.secretKey, &why),
                                     world.f.json(), world.f.sig(), &why);

        REQUIRE_MESSAGE(editor, why);

        certs::RenewalRound round;

        round.addGrants(world.catalog({ package }).dump());
        round.addGrants("no catalogue");

        const auto carried = certs::RenewalRound::parse(round.toJson(), &why);

        REQUIRE_MESSAGE(carried, why);
        UPDRAFT_COMPARE(carried->releases.size(), std::size_t(1));
        CHECK_EQ(editor->keepReleasesOf("server", carried->releases), 0);
        CHECK_EQ(editor->keepReleasesOf("pat", carried->releases), 1);
        CHECK((editor->file().keptGrants.size() == 1 && editor->file().keptReleases.empty()));
        world.f.file = editor->file();

        const auto hasId = [](const Account& a)
        {
            return a.id == "pat";
        };

        std::erase_if(world.f.file.accounts, hasId);

        const Trust trust = world.f.trust();
        const auto now = base::Time::now();

        CHECK(Catalog::grantOf(package, trust, "aa", now, &why));
        CHECK(Catalog::grantOf(package, trust, "", now, &why));
        CHECK(!Catalog::grantOf(late, trust, "aa", now, &why));

        // the same words are no release: each list is for one kind
        CHECK_NE(trust.verifyRelease(package.grant, package.grantSignatures, "aa", now), "");
        CHECK_EQ(editor->forgetReleasesOf("pat", carried->releases), 1);
    }

    static std::string problemAfter(const std::function<void(Catalog&)>& change)
    {
        World world;
        Catalog catalog = world.catalog({ world.package("app", world.pat), world.package("tool", world.pat) });

        change(catalog);
        return catalog.problem();
    }

    void whatIsRefusedAsAWhole()
    {
        const auto change = [](Catalog&) {};

        CHECK_EQ(problemAfter(change), "");

        const auto setUnknownCategory = [](Catalog& c)
        {
            c.packages[1].category = "games";
        };

        CHECK_EQ(problemAfter(setUnknownCategory), "tool: there is no category games");

        const auto setHiddenName = [](Catalog& c)
        {
            c.packages[1].name = "App\xE2\x80\xAEppa";
        };

        CHECK_EQ(problemAfter(setHiddenName),
                 "tool: name must be one line of 1 to 60 characters, with no control or invisible ones");

        const auto setTwoLineSummary = [](Catalog& c)
        {
            c.packages[1].summary = "a\nb";
        };

        CHECK_EQ(problemAfter(setTwoLineSummary),
                 "tool: summary must be one line of at most 200 characters, with no control or invisible ones");

        const auto setTwoLineDescription = [](Catalog& c)
        {
            c.packages[1].description = "a\nb";
        };

        CHECK_EQ(problemAfter(setTwoLineDescription), "");

        const auto setScriptHomepage = [](Catalog& c)
        {
            c.packages[1].homepage = "javascript:alert(1)";
        };

        CHECK_EQ(problemAfter(setScriptHomepage), "tool: homepage must be a web address");

        const auto setPathAsIcon = [](Catalog& c)
        {
            c.packages[1].icon = "../../etc/passwd";
        };

        CHECK_EQ(problemAfter(setPathAsIcon), "tool: icon must be a SHA-256");

        const auto repeatPackage = [](Catalog& c)
        {
            c.packages.push_back(c.packages[0]);
        };

        CHECK_EQ(problemAfter(repeatPackage), "there are two packages app");

        const auto nestTooDeep = [](Catalog& c)
        {
            c.categories.push_back({ "x", "X", "beta" });
        };

        CHECK_EQ(problemAfter(nestTooDeep),
                 "category x belongs under one that is at the top"); // two levels, so never a circle

        const auto nestInItself = [](Catalog& c)
        {
            c.categories.push_back({ "x", "X", "x" });
        };

        CHECK_EQ(problemAfter(nestInItself), "category x belongs under one that is at the top");

        const auto listMissingPackage = [](Catalog& c)
        {
            c.collections =
            {
                {
                    "new",
                    "New",
                    "",
                    { "app", "gone" }
                }
            };
        };

        CHECK_EQ(problemAfter(listMissingPackage), "collection new: there is no package gone");

        const auto breakGrant = [](Catalog& c)
        {
            c.packages[0].grantSignatures = "x";
        };

        CHECK_EQ(
            problemAfter(breakGrant), "app: its grant: " +
                                          []
                                          {
                                              std::string why;

                                              Signatures::read(Json(Json::Array{}), &why);
                                              return why;
                                          }());

        const auto setLongDescription = [](Catalog& c)
        {
            c.packages[0].description.assign(8001, 'x');
        };

        CHECK_EQ(problemAfter(setLongDescription),
                 "app: description must be text of at most 8000 characters, with no control or invisible ones");

        const auto addTooMany = [](Catalog& c)
        {
            for (int i = 0; i < 300; ++i)
            {
                c.packages.push_back(c.packages[0]);
                c.packages.back().description.assign(8000, 'x');
            }
        };

        CHECK_EQ(problemAfter(addTooMany), "it is too large");
    }

    void whoItIsFor()
    {
        Catalog::Package package;

        CHECK((package.isFor({}) && package.runsOn("linux-amd64")));
        package.audience = { "lab", "it" };
        package.platforms = { "macos-arm64" };
        CHECK((package.isFor({ "sales", "it" }) && !package.isFor({ "sales" }) && !package.isFor({}) &&
               package.runsOn("macos-arm64") && !package.runsOn("linux-amd64")));
        CHECK_EQ(Catalog::beside("a/b/channels.json"), "a/b/catalog.json");
        CHECK_EQ(Catalog::beside("channels.json"), "catalog.json");
    }

    // One reason for each thing that stands in the way, the most lasting one first.
    void whatAMachineIsOffered()
    {
        Catalog::Package package;
        package.id = "app";

        const auto facts = [&]
        {
            SoftwareOffer::Facts currentFacts;
            currentFacts.package = &package;
            currentFacts.grant = Grant{};
            currentFacts.platform = "linux-amd64";

            currentFacts.target.clear();
            currentFacts.requests = true;
            return currentFacts;
        };

        const auto install = [&](const std::function<void(SoftwareOffer::Facts&)>& change)
        {
            auto currentFacts = facts();

            change(currentFacts);
            return SoftwareOffer(currentFacts).install();
        };

        const auto product = [](auto&) {};

        CHECK_EQ(install(product), "");

        const auto turnPortalOff = [](auto& f)
        {
            f.portal = false;
            f.working = true;
        };

        CHECK_EQ(install(turnPortalOff), "off");

        const auto setWorking = [](auto& f)
        {
            f.working = f.managed = true;
        };

        CHECK_EQ(install(setWorking), "working");

        const auto setManaged = [](auto& f)
        {
            f.managed = true;
        };

        CHECK_EQ(install(setManaged), "managed");

        const auto dropPackage = [](auto& f)
        {
            f.package = nullptr;
        };

        CHECK_EQ(install(dropPackage), "not-offered");

        const auto dropGrant = [](auto& f)
        {
            f.grant.reset();
        };

        CHECK_EQ(install(dropGrant), "not-granted");

        const auto setInstalled = [](auto& f)
        {
            f.installed = "1.0";
        };

        CHECK_EQ(install(setInstalled), "installed");

        const auto setNewer = [](auto& f)
        {
            f.installed = "1.0";
            f.newer = true;
        };

        CHECK_EQ(install(setNewer), "");

        const auto setNotYet = [](auto& f)
        {
            f.target = "not-yet";
            f.paused = true;
        };

        CHECK_EQ(install(setNotYet), "not-yet");

        const auto setPaused = [](auto& f)
        {
            f.paused = true;
        };

        CHECK_EQ(install(setPaused), "paused");

        const auto turnVendorsOff = [](auto& f)
        {
            f.grant->vendor.emplace();
            f.vendors = false;
        };

        CHECK_EQ(install(turnVendorsOff), "vendor-off");
        package.approval = true;

        const auto changeNothing = [](auto&) {};

        CHECK_EQ(install(changeNothing), "approval");

        const auto setChosen = [](auto& f)
        {
            f.chosen = true;
        };

        CHECK_EQ(install(setChosen), "");
        CHECK_EQ(SoftwareOffer(facts()).request(), "");
        CHECK_EQ(SoftwareOffer(facts()).state(), "available");
        package.listed = package.removable = false;

        const auto changeNothingHere = [](auto&) {};

        CHECK_EQ(install(changeNothingHere), "not-offered");

        auto currentFacts = facts();

        CHECK_EQ(SoftwareOffer(currentFacts).remove(true), "not-installed");
        currentFacts.installed = "1.0";
        CHECK_EQ(SoftwareOffer(currentFacts).remove(true), "not-offered"); // nobody here chose it
        currentFacts.chosen = true;
        CHECK_EQ(SoftwareOffer(currentFacts).remove(true), "not-removable");
        CHECK_EQ(SoftwareOffer(currentFacts).remove(false), ""); // the fleet may
        currentFacts.removal = "by-hand";
        CHECK_EQ(SoftwareOffer(currentFacts).remove(false), "by-hand");
        currentFacts.managed = true;
        CHECK_EQ(SoftwareOffer(currentFacts).remove(false), "managed");

        for (const char* why :
        {
            "off", "working", "managed", "not-offered", "not-granted", "installed", "not-installed", "other-platform",
            "policy", "no-version", "not-yet", "paused", "vendor-off", "packages-off", "approval", "not-removable",
            "by-hand", "not-needed", "asked", "note"
        })
        {
            CHECK_NE(SoftwareOffer::text(why), why);
        }
    }

    // A withdrawn grant stays withdrawn, also when somebody shows the older one again.
    void aRequestStandsForADay()
    {
        const base::TimePoint asked = base::Time::now();

        const auto after = [&](std::chrono::minutes t)
        {
            return SoftwareOffer::stands(asked, asked + t);
        };

        CHECK((after(std::chrono::minutes(0)) && after(std::chrono::minutes(1439))));
        CHECK((!after(std::chrono::minutes(1440)) && !after(std::chrono::minutes(-1)))); // the clock went back
    }

    void anOlderGrantDoesNotComeBack()
    {
        GrantNumbers numbers;
        Grant grant;
        grant.package = "app";
        grant.number = 3;
        bool news = false;

        CHECK((numbers.take(grant, &news) && news));
        news = false;
        CHECK((numbers.take(grant, &news) && !news));
        grant.number = 2;
        CHECK(!numbers.take(grant, &news));

        GrantNumbers again;

        CHECK((again.restore(numbers.toJson()) && !again.take(grant, &news)));
        CHECK(!again.restore("damaged"));
        CHECK(!again.take(grant, &news)); // what was known stays
        CHECK((again.restore("") && again.take(grant, &news)));
    }
};

UPDRAFT_CASE(TstCatalog, whatAGrantCanSay)
UPDRAFT_CASE(TstCatalog, whoLetItIn)
UPDRAFT_CASE(TstCatalog, aPersonForSomeMachines)
UPDRAFT_CASE(TstCatalog, aGrantOutlivesItsCertificate)
UPDRAFT_CASE(TstCatalog, whatIsRefusedAsAWhole)
UPDRAFT_CASE(TstCatalog, whoItIsFor)
UPDRAFT_CASE(TstCatalog, whatAMachineIsOffered)
UPDRAFT_CASE(TstCatalog, aRequestStandsForADay)
UPDRAFT_CASE(TstCatalog, anOlderGrantDoesNotComeBack)
