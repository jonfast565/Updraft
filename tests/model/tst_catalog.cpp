// The catalogue and its grants: what a fleet offers, and who let it in.
#include "Test.h"
#include "TestFleet.h"
#include "updraft/certs/RenewalRound.h"
#include "updraft/certs/TrustEditor.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/SoftwareOffer.h"

#include <functional>

using namespace updraft;
using base::Crypto;
using base::Json;
using test::TestFleet;

class TstCatalog
{
public:
    struct World
    {
        TestFleet f;
        std::string pat = f.person("pat", { "grant" }, "Pat from IT"),
                    server = f.service("server", { "policy", "software" });

        Catalog::Package package(const std::string& id, const std::string& secret, std::int64_t number = 1) const
        {
            Catalog::Package p;
            p.id = id;
            p.name = "The " + id;
            Grant g;
            g.package = id;
            g.number = number;
            g.issued = f.start;
            g.kind = Grant::Kind::Release;
            p.grant = g.dump();
            p.grantSignatures = Signatures::file(DocumentKind::Grant, p.grant, secret);
            return p;
        }

        Catalog catalog(std::vector<Catalog::Package> packages) const
        {
            Catalog c;
            c.serial = 1;
            c.issued = f.start;

            c.categories =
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

            c.packages = std::move(packages);
            return c;
        }
    };

    static std::string grantProblem(const std::string& rest)
    {
        std::string why;
        const auto g = Grant::parse(
            R"({"format":1,"package":"app","number":2,"issued":"2026-12-24T00:00:00Z",)" + rest + "}", &why);
        CHECK((g || !why.empty()));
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

        const Grant g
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

        const auto same = Grant::parse(g.dump(), &why);
        REQUIRE_MESSAGE(same, why);
        CHECK(
            (same->dump() == g.dump() && same->systemName("apt") == "firefox-esr" && same->systemName("brew").empty()));
    }

    void whoLetItIn()
    {
        World w;
        const Trust t = w.f.trust();
        const auto now = base::Time::now();
        std::string why;
        CHECK(Catalog::grantOf(w.package("app", w.pat), t, "aa", now, &why));
        // the server signs the catalogue, and can never let anything in itself
        CHECK(!Catalog::grantOf(w.package("app", w.server), t, "aa", now, &why));
        CHECK_EQ(why, "server may not approve this: it needs the right 'grant'");
        auto moved = w.package("app", w.pat);
        moved.id = "other"; // a grant for one package put on another
        CHECK(!Catalog::grantOf(moved, t, "aa", now, &why));
        CHECK_EQ(why, "its grant is for app");
        CHECK_EQ(w.catalog({ moved }).problem(), "other: its grant is for app");
        auto changed = w.package("app", w.pat);
        changed.grant =
            Grant
            {
                "app",
                2,
                w.f.start,
                Grant::Kind::Release,
                {},
                Grant::Vendor
                {
                { "evil.example" },
                {}
                },
                {}
            }.dump();
        CHECK(!Catalog::grantOf(changed, t, "aa", now, &why));
        // signed as something else by the same person
        auto other = w.package("app", w.pat);
        other.grantSignatures = Signatures::file(DocumentKind::Release, other.grant, w.pat);
        CHECK(!Catalog::grantOf(other, t, "aa", now, &why));
    }

    void aPersonForSomeMachines()
    {
        World w;
        w.f.account("pat").allMachines = false;
        w.f.account("pat").machines = { "aabb" };
        const Trust t = w.f.trust();
        std::string why;
        const auto p = w.package("app", w.pat);
        CHECK(Catalog::grantOf(p, t, "aabb", base::Time::now(), &why));
        CHECK(!Catalog::grantOf(p, t, "ccdd", base::Time::now(), &why));
        CHECK_EQ(why, "Pat from IT may not approve for this machine");
        CHECK(Catalog::grantOf(p, t, "", base::Time::now(), &why)); // whoever publishes it
    }

    // What was let in stays in when the certificate that signed it is renewed, and nothing else that was signed with it.
    void aGrantOutlivesItsCertificate()
    {
        World w;
        const auto p = w.package("app", w.pat), late = w.package("late", w.pat);
        std::string why;
        auto editor = certs::TrustEditor::open(*certs::Issuer::with(w.f.root.front(), w.f.rootPair.secretKey, &why),
                                               w.f.json(), w.f.sig(), &why);
        REQUIRE_MESSAGE(editor, why);
        certs::RenewalRound r;
        r.addGrants(w.catalog({ p }).dump());
        r.addGrants("no catalogue");
        const auto carried = certs::RenewalRound::parse(r.toJson(), &why);
        REQUIRE_MESSAGE(carried, why);
        UPDRAFT_COMPARE(carried->releases.size(), std::size_t(1));
        CHECK_EQ(editor->keepReleasesOf("server", carried->releases), 0);
        CHECK_EQ(editor->keepReleasesOf("pat", carried->releases), 1);
        CHECK((editor->file().keptGrants.size() == 1 && editor->file().keptReleases.empty()));
        w.f.file = editor->file();
        std::erase_if(w.f.file.accounts,
                      [](const Account& a)
                      {
                          return a.id == "pat";
                      });
        const Trust t = w.f.trust();
        const auto now = base::Time::now();
        CHECK(Catalog::grantOf(p, t, "aa", now, &why));
        CHECK(Catalog::grantOf(p, t, "", now, &why));
        CHECK(!Catalog::grantOf(late, t, "aa", now, &why));
        // the same words are no release: each list is for one kind
        CHECK_NE(t.verifyRelease(p.grant, p.grantSignatures, "aa", now), "");
        CHECK_EQ(editor->forgetReleasesOf("pat", carried->releases), 1);
    }

    static std::string problemAfter(const std::function<void(Catalog&)>& change)
    {
        World w;
        Catalog c = w.catalog({ w.package("app", w.pat), w.package("tool", w.pat) });
        change(c);
        return c.problem();
    }

    void whatIsRefusedAsAWhole()
    {
        CHECK_EQ(problemAfter([](Catalog&) {}), "");
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         c.packages[1].category = "games";
                     }),
                 "tool: there is no category games");
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         c.packages[1].name = "App\xE2\x80\xAEppa";
                     }),
                 "tool: name must be one line of 1 to 60 characters, with no control or invisible ones");
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         c.packages[1].summary = "a\nb";
                     }),
                 "tool: summary must be one line of at most 200 characters, with no control or invisible ones");
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         c.packages[1].description = "a\nb";
                     }),
                 "");
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         c.packages[1].homepage = "javascript:alert(1)";
                     }),
                 "tool: homepage must be a web address");
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         c.packages[1].icon = "../../etc/passwd";
                     }),
                 "tool: icon must be a SHA-256");
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         c.packages.push_back(c.packages[0]);
                     }),
                 "there are two packages app");
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         c.categories.push_back({ "x", "X", "beta" });
                     }),
                 "category x belongs under one that is at the top"); // two levels, so never a circle
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         c.categories.push_back({ "x", "X", "x" });
                     }),
                 "category x belongs under one that is at the top");
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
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
                     }),
                 "collection new: there is no package gone");
        CHECK_EQ(
            problemAfter(
                [](Catalog& c)
                {
                    c.packages[0].grantSignatures = "x";
                }),
            "app: its grant: " +
                []
                {
                    std::string why;
                    Signatures::read(Json(Json::Array{}), &why);
                    return why;
                }());
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         c.packages[0].description.assign(8001, 'x');
                     }),
                 "app: description must be text of at most 8000 characters, with no control or invisible ones");
        CHECK_EQ(problemAfter(
                     [](Catalog& c)
                     {
                         for (int i = 0; i < 300; ++i)
                         {
                             c.packages.push_back(c.packages[0]);
                             c.packages.back().description.assign(8000, 'x');
                         }
                     }),
                 "it is too large");
    }

    void whoItIsFor()
    {
        Catalog::Package p;
        CHECK((p.isFor({}) && p.runsOn("linux-amd64")));
        p.audience = { "lab", "it" };
        p.platforms = { "macos-arm64" };
        CHECK((p.isFor({ "sales", "it" }) && !p.isFor({ "sales" }) && !p.isFor({}) && p.runsOn("macos-arm64") &&
               !p.runsOn("linux-amd64")));
        CHECK_EQ(Catalog::beside("a/b/channels.json"), "a/b/catalog.json");
        CHECK_EQ(Catalog::beside("channels.json"), "catalog.json");
    }

    // One reason for each thing that stands in the way, the most lasting one first.
    void whatAMachineIsOffered()
    {
        Catalog::Package p;
        p.id = "app";
        const auto facts = [&]
        {
            SoftwareOffer::Facts f;
            f.package = &p;
            f.grant = Grant{};
            f.platform = "linux-amd64";
            f.target.clear();
            f.requests = true;
            return f;
        };

        const auto install = [&](const std::function<void(SoftwareOffer::Facts&)>& change)
        {
            auto f = facts();
            change(f);
            return SoftwareOffer(f).install();
        };

        CHECK_EQ(install([](auto&) {}), "");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.portal = false;
                         f.working = true;
                     }),
                 "off");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.working = f.managed = true;
                     }),
                 "working");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.managed = true;
                     }),
                 "managed");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.package = nullptr;
                     }),
                 "not-offered");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.grant.reset();
                     }),
                 "not-granted");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.installed = "1.0";
                     }),
                 "installed");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.installed = "1.0";
                         f.newer = true;
                     }),
                 "");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.target = "not-yet";
                         f.paused = true;
                     }),
                 "not-yet");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.paused = true;
                     }),
                 "paused");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.grant->vendor.emplace();
                         f.vendors = false;
                     }),
                 "vendor-off");
        p.approval = true;
        CHECK_EQ(install([](auto&) {}), "approval");
        CHECK_EQ(install(
                     [](auto& f)
                     {
                         f.chosen = true;
                     }),
                 "");
        CHECK_EQ(SoftwareOffer(facts()).request(), "");
        CHECK_EQ(SoftwareOffer(facts()).state(), "available");
        p.listed = p.removable = false;
        CHECK_EQ(install([](auto&) {}), "not-offered");

        auto f = facts();
        CHECK_EQ(SoftwareOffer(f).remove(true), "not-installed");
        f.installed = "1.0";
        CHECK_EQ(SoftwareOffer(f).remove(true), "not-offered"); // nobody here chose it
        f.chosen = true;
        CHECK_EQ(SoftwareOffer(f).remove(true), "not-removable");
        CHECK_EQ(SoftwareOffer(f).remove(false), ""); // the fleet may
        f.removal = "by-hand";
        CHECK_EQ(SoftwareOffer(f).remove(false), "by-hand");
        f.managed = true;
        CHECK_EQ(SoftwareOffer(f).remove(false), "managed");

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
        GrantNumbers n;
        Grant g;
        g.package = "app";
        g.number = 3;
        bool news = false;
        CHECK((n.take(g, &news) && news));
        news = false;
        CHECK((n.take(g, &news) && !news));
        g.number = 2;
        CHECK(!n.take(g, &news));
        GrantNumbers again;
        CHECK((again.restore(n.toJson()) && !again.take(g, &news)));
        CHECK(!again.restore("damaged"));
        CHECK(!again.take(g, &news)); // what was known stays
        CHECK((again.restore("") && again.take(g, &news)));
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
