// Changing the catalogue: what a console asks for, what a server may make of it, and what only a person can let in.
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/model/Signatures.h"
#include "updraft/publish/CatalogChanges.h"
#include "updraft/publish/Destination.h"
#include "updraft/publish/PolicyPublisher.h"

using namespace updraft;
using base::Json;
using publish::CatalogChanges;
using publish::CatalogEditor;
using test::TestFleet;

class TstCatalogChanges
{
public:
    TestFleet f;
    std::string pat = f.person("pat", { "grant" });
    std::string server = f.service("server", { "policy", "software" });
    Trust trust = f.trust();
    base::TimePoint now = base::Time::now();
    CatalogEditor editor = *CatalogEditor::parse("");

    Json grant(const std::string& id, const std::string& secret, std::int64_t number = 0,
               Grant::Kind kind = Grant::Kind::Release) const
    {
        Grant currentGrant;
        currentGrant.package = id;
        currentGrant.number = number ? number : editor.nextNumber(id, now);
        currentGrant.issued = f.start;
        currentGrant.kind = kind;

        return Json()
            .set("do", "grant")
            .set("text", currentGrant.dump())
            .set("signatures", Signatures::file(DocumentKind::Grant, currentGrant.dump(), secret));
    }

    std::string make(std::vector<Json> changes)
    {
        std::string why;
        Json list = Json::Array{};

        for (Json& c : changes)
        {
            list.push(std::move(c));
        }

        const auto parsed = CatalogChanges::parse(list, &why);

        return parsed ? parsed->apply(&editor, trust, now) : why;
    }

    static Json change(const char* what) { return Json().set("do", what); }

    static Json describe(const std::string& id, Json fields)
    {
        return change("describe").set("package", id).set("fields", std::move(fields));
    }

    void aPackageIsLetInAndDescribed()
    {
        CHECK_EQ(make(
        {
            change("category").set("id", "browsers").set("name", "Browsers"), grant("firefox", pat),
            describe("firefox", Json()
                                    .set("name", "Firefox")
                                    .set("category", "browsers")
                                    .set("approval", true)
                                    .set("summary", "Web browser"))
        }),
                 "");

        const auto* found = editor.catalog().find("firefox");

        REQUIRE(found);
        CHECK((found->name == "Firefox" && found->approval && found->category == "browsers"));
        CHECK_EQ(make({ describe("firefox", Json().set("summary", Json()).set("approval", false)) }), "");
        found = editor.catalog().find("firefox");
        CHECK((found->summary.empty() && !found->approval && found->name == "Firefox"));
        CHECK_EQ(make(
        {
            change("collection")
                .set("id", "new")
                .set("name", "New")
                .set("packages", Json(Json::Array{ "firefox" }))
        }),
                 "");
        CHECK_EQ(make({ change("remove").set("package", "firefox") }), "");
        CHECK((editor.catalog().packages.empty() && editor.catalog().collections.at(0).packages.empty()));
        CHECK_EQ(
            make({ change("remove-collection").set("id", "new"), change("remove-category").set("id", "browsers") }),
            "");
    }

    void onlyAPersonLetsSomethingIn()
    {
        CHECK_EQ(make({ grant("app", server) }),
                 "the grant for app does not count: server may not approve this: it needs the right 'grant'");
        CHECK_EQ(make({ grant("app", pat, 5) }), "");
        CHECK_EQ(make({ grant("app", pat, 5) }), "the grant for app is not newer than the one that is there");
        CHECK_EQ(make({ grant("app", pat, 4) }), "the grant for app is not newer than the one that is there");
        CHECK(editor.nextNumber("app", now) > 1700000000); // one that was taken off and comes back is still newer
        CHECK_EQ(make({ grant("app", pat, 0, Grant::Kind::Withdrawn) }), "");

        for (const char* field : { "id", "grant" })
        {
            CHECK_EQ(make({ describe("app", Json().set(field, "x")) }),
                     "a package's id and grant are not text to change");
        }

        CHECK_EQ(make({ describe("app", Json().set("command", "x")) }), "app has an unknown member 'command'");
    }

    // A server could put in a grant nobody signed, with a number nothing can follow. It must not keep a person from
    // withdrawing the real one.
    void aMadeUpNumberStandsInNobodysWay()
    {
        const CatalogEditor kept = editor; // the cases of a suite share it

        CHECK_EQ(make({ grant("app", pat) }), "");

        Json there = Json::parse(editor.catalog().dump())->set("serial", 1);
        Json::Array packages = there["packages"].array();
        Json approvedOne = packages[0]["grant"];
        Json one = *Json::parse(approvedOne["text"].asString());

        packages[0].set("grant",
                        approvedOne.set("text", one.set("number", std::int64_t(9'000'000'000'000'000)).dump()));

        const auto made = CatalogEditor::parse(there.set("packages", Json(std::move(packages))).dump());

        REQUIRE(made);
        editor = *made;
        CHECK(editor.nextNumber("app", now) < 9'000'000'000'000);
        CHECK_EQ(make({ grant("app", pat, 0, Grant::Kind::Withdrawn) }), "");
        editor = kept;
    }

    // What somebody withdrew who has since left does not come back with the older grant.
    void aWithdrawalOutlivesItsApprover()
    {
        const CatalogEditor kept = editor;
        const Trust before = trust;
        TestFleet fleet;
        const std::string ann = fleet.person("ann", { "grant" });
        const std::string ben = fleet.person("ben", { "grant" });

        trust = fleet.trust();

        const Json old = grant("left", ann);

        CHECK_EQ(make({ old }), "");
        CHECK_EQ(make({ grant("left", ben, 0, Grant::Kind::Withdrawn) }), "");

        const auto hasId = [](const Account& a)
        {
            return a.id == "ben";
        };

        std::erase_if(fleet.file.accounts, hasId);
        trust = fleet.trust();
        CHECK_EQ(make({ old }), "the grant for left is not newer than the one that is there");
        editor = kept;
        trust = before;
    }

    void allOfItOrNothing()
    {
        CHECK_EQ(make({ grant("app", pat) }), "");

        const std::string before = editor.catalog().dump();

        CHECK_EQ(make({ describe("app", Json().set("name", "New")), describe("gone", Json().set("name", "x")) }),
                 "there is no package gone");
        CHECK_EQ(make({ describe("app", Json().set("category", "gone")) }), "app: there is no category gone");
        CHECK_EQ(make(
        {
            change("category").set("id", "x").set("name", "X"), describe("app", Json().set("category", "x")),
            change("remove-category").set("id", "x")
        }),
                 "app: there is no category x");
        CHECK_EQ(make({ change("run").set("package", "app") }), "\"run\" is not a change to a catalogue");
        CHECK_EQ(make({ change("remove") }), "remove needs \"package\"");
        CHECK_EQ(make({ change("remove").set("package", "app").set("force", true) }), "remove has no \"force\"");
        CHECK_EQ(make({ change("expire").set("days", 99999) }),
                 "a catalogue can be valid for 1 to 3650 days, or for ever");
        CHECK_EQ(make({}), "expected a list of 1 to 500 changes");
        CHECK_EQ(editor.catalog().dump(), before);
    }

    void itIsApprovedAndPublished()
    {
        test::TempDir dir;
        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = dir.path();
        const publish::PolicyPublisher folder(to, {});

        REQUIRE((folder.catalog() && folder.catalog()->json.empty()));
        CHECK_EQ(make({ grant("app", pat), change("expire").set("days", 30) }), "");

        std::string why;
        auto first = editor;
        const auto one = first.finish(server, &why, now);

        REQUIRE_MESSAGE(one, why);
        CHECK((one->serial == 1 && first.catalog().expires && !first.catalog().expired(now) &&
               first.catalog().expired(now + 31 * TestFleet::kDay)));
        CHECK_EQ(folder.publishCatalog({ one->json, one->signature }, trust).why, "");
        CHECK_EQ(folder.catalog()->json, one->json);

        const auto other = editor.finish(server, &why, now + std::chrono::hours(1)); // made from the same one

        REQUIRE(other);
        CHECK(folder.publishCatalog({ other->json, other->signature }, trust).taken);

        auto next = *CatalogEditor::parse(one->json);
        const auto byPat = next.finish(pat, &why, now); // may let software in, but does not decide what is shown

        REQUIRE(byPat);
        CHECK_EQ(folder.publishCatalog({ byPat->json, byPat->signature }, trust).why,
                 "Machines would refuse this catalogue: pat may not approve this: it needs the right 'software'");
        CHECK_EQ(CatalogChanges::parse(Json(Json::Array
        {
            grant("app", pat, 0, Grant::Kind::Withdrawn), describe("app", Json().set("name", "A"))
        }),
                                       &why)
                     ->describe(),
                 "withdraw app; describe app (name)");
    }
};

UPDRAFT_CASE(TstCatalogChanges, aPackageIsLetInAndDescribed)
UPDRAFT_CASE(TstCatalogChanges, onlyAPersonLetsSomethingIn)
UPDRAFT_CASE(TstCatalogChanges, aMadeUpNumberStandsInNobodysWay)
UPDRAFT_CASE(TstCatalogChanges, aWithdrawalOutlivesItsApprover)
UPDRAFT_CASE(TstCatalogChanges, allOfItOrNothing)
UPDRAFT_CASE(TstCatalogChanges, itIsApprovedAndPublished)
