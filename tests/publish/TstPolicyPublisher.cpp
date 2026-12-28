// Publishing a signed policy to a folder and to GitHub (a stand-in): it is there, read back, or the reason is said;
// nobody else's change is ever taken back.
#include "Bench.h"
#include "support/StaticHost.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/publish/Destination.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/publish/TrustFiles.h"

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Text;
using publish::Destination;
using publish::PolicyFile;
using publish::PolicyPublisher;

class TstPolicyPublisher
{
public:
    void itIsThereAndNobodysChangeIsTakenBack()
    {
        Bench bench;
        for (const Destination& d : { bench.folder, bench.github })
        {
            const PolicyPublisher publisher(d, "t0ken");
            const PolicyFile one = bench.next({}, "1.0.0");
            const PolicyFile two = bench.next(one, "2.0.0");
            const PolicyFile rival = bench.next(one, "3.0.0");
            const PolicyFile three = bench.next(two, "4.0.0");

            REQUIRE((publisher.current() && publisher.current()->json.empty()));
            UPDRAFT_COMPARE(publisher.check(one), std::string());
            UPDRAFT_COMPARE(publisher.publish(one, bench.pub).why, std::string());
            UPDRAFT_COMPARE(publisher.current()->json, one.json);
            UPDRAFT_COMPARE(publisher.current()->signature, one.signature);
            UPDRAFT_COMPARE(publisher.publish(one, bench.pub).why, std::string()); // again is no harm
            UPDRAFT_COMPARE(publisher.check(one), std::string());
            REQUIRE(Text::contains(publisher.check(two),
                                   "is not the published one")); // ahead, or another policy altogether
            UPDRAFT_COMPARE(publisher.publish(rival, bench.pub).why, std::string()); // a colleague was first
            REQUIRE(Text::contains(publisher.check(two), "another one than yours"));
            REQUIRE(Text::contains(publisher.publish(two, bench.pub).why, "another one than yours"));
            REQUIRE(Text::contains(publisher.publish(one, bench.pub).why, "newer than yours"));
            UPDRAFT_COMPARE(publisher.current()->json, rival.json);

            const auto stranger = Crypto::generateKeyPair();

            REQUIRE(Text::contains(publisher.publish(three, Bench::with(stranger)).why,
                                   "Machines would refuse this policy"));
            REQUIRE(Text::contains(publisher.publish({ three.json + " ", three.signature }, bench.pub).why,
                                   "Machines would refuse this policy"));
        }
    }

    void aCopyFollowsWhatIsPublished()
    {
        Bench bench;
        const PolicyPublisher publisher(bench.github, "t0ken");
        const std::string copy = bench.dir.filePath("copies/acme/channels.json");
        bool changed = true;

        REQUIRE(Text::contains(publisher.bringUpToDate(copy, &changed), "Nothing is published"));

        const PolicyFile one = bench.next({}, "1.0.0");
        const PolicyFile two = bench.next(one, "2.0.0");
        const PolicyFile three = bench.next(two, "3.0.0");

        REQUIRE(publisher.publish(two, bench.pub).why.empty());
        REQUIRE((publisher.bringUpToDate(copy, &changed).empty() && changed));
        UPDRAFT_COMPARE(PolicyFile::read(copy, nullptr)->json, two.json);
        REQUIRE((publisher.bringUpToDate(copy, &changed).empty() && !changed));
        REQUIRE(three.write(copy, nullptr)); // signed here, not published yet: kept
        REQUIRE((publisher.bringUpToDate(copy, &changed).empty() && !changed));
        REQUIRE(one.write(copy, nullptr));
        REQUIRE((publisher.bringUpToDate(copy, &changed).empty() && changed));
    }

    void whyItIsNotThere()
    {
        Bench bench;
        const PolicyFile one = bench.next({}, "1.0.0");

        REQUIRE(
            Text::contains(PolicyPublisher(bench.github, "wrong").publish(one, bench.pub).why, "bad or missing token"));

        for (const auto& r : bench.gh.requests())
        {
            REQUIRE(!Text::contains(r.body, "t0ken"));
        }

        Destination gone = bench.folder;
        gone.folder = bench.dir.filePath("not-mounted");

        REQUIRE(Text::contains(PolicyPublisher(gone, {}).publish(one, bench.pub).why,
                               "The folder is not there")); // an unplugged disk is not made up
        REQUIRE(!Fs::existsAny(gone.folder));
        bench.gh.failNext = 50;
        REQUIRE(!PolicyPublisher(bench.github, "t0ken").publish(one, bench.pub).why.empty());
        bench.gh.failNext = 0;

        // half of it: the document without its signature. The next try completes it.
        bench.gh.setFile("acme", "policy", "channels.json", one.json);
        UPDRAFT_COMPARE(PolicyPublisher(bench.github, "t0ken").publish(one, bench.pub).why, std::string());
        UPDRAFT_COMPARE(bench.gh.fileData("acme", "policy", "channels.json.sig"), one.signature);
    }

    void aDestinationReadsBackOrIsRefused()
    {
        Bench bench;

        for (const Destination& d : { Destination(), bench.folder, bench.github })
        {
            const auto back = Destination::fromJson(d.toJson());

            REQUIRE(back);
            UPDRAFT_COMPARE(back->toJson().dump(), d.toJson().dump());
        }

        const auto bad = [](Destination d, auto change)
        {
            change(d);
            return !d.problem().empty() && !Destination::fromJson(d.toJson());
        };

        const auto leaveFolder = [](Destination& d)
        {
            d.path = "../elsewhere.json";
        };

        REQUIRE(bad(bench.folder, leaveFolder));

        const auto dropFolder = [](Destination& d)
        {
            d.folder.clear();
        };

        REQUIRE(bad(bench.folder, dropFolder));

        const auto setShortRepo = [](Destination& d)
        {
            d.repo = "acme";
        };

        REQUIRE(bad(bench.github, setShortRepo));

        const auto setPlainApi = [](Destination& d)
        {
            d.api = "http://ghe.example/api/v3";
        };

        REQUIRE(bad(bench.github,
                    setPlainApi)); // the token would go in clear
        REQUIRE(!Destination::fromJson(base::Json().set("kind", "ftp")));
    }

    // Two edits of an old copy have the higher number, and would bring back whoever was revoked in between.
    void aRevocationIsNotTakenBack()
    {
        test::TempDir dir;
        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = dir.path();
        const PolicyPublisher publisher(to, {});
        test::TestFleet fleet;

        fleet.person("alex", { "release" });
        fleet.person("eve", { "release" });

        const auto files = [&]
        {
            return publish::TrustFiles
            {
                fleet.json(),
                fleet.sig(),
                fleet.roots()
            };
        };

        const auto first = files();

        UPDRAFT_COMPARE(publisher.publishTrust(first, {}), std::string());

        const auto with = fleet.file.accounts;

        fleet.file.accounts.pop_back();
        fleet.file.serial = 2;

        const auto revoked = files();

        UPDRAFT_COMPARE(publisher.publishTrust(revoked, first), std::string());
        UPDRAFT_COMPARE(publisher.publishTrust(revoked, first), std::string()); // again: it is there
        fleet.file.accounts = with;
        fleet.file.serial = 9;
        REQUIRE(Text::contains(publisher.publishTrust(files(), first), "Somebody else changed the trust file"));
        REQUIRE(publisher.trustFiles()->json == revoked.json);

        // a new root, stopped after each of its files: the same again goes on from there
        fleet.file.accounts.pop_back();
        fleet.file.serial = 3;
        fleet.changeRoot();

        const auto next = files();

        const std::pair<const char*, const std::string*> order[] =
        {
            {
                "roots.json",
                &next.roots
            },
            {
                "trust.json",
                &next.json
            },
            {
                "trust.json.sig",
                &next.signature
            }
        };

        for (const auto& [name, bytes] : order)
        {
            REQUIRE(base::Fs::writeFileAtomic(dir.path() + "/" + name, *bytes));

            const auto now = publisher.trustFiles();
            Trust machine = certs::Certificate::trustIn(fleet.root.front());
            std::string why;

            machine.take(revoked.json, revoked.signature, &why);
            machine.take(now->json, now->signature, &why, now->roots);

            const bool all = *now == next;

            REQUIRE((machine.serial() == (all ? 3 : 2) &&
                     machine.root() == fleet.root[all ? 1 : 0].key())); // nobody moves half way
            UPDRAFT_COMPARE(publisher.publishTrust(next, revoked), std::string());
            REQUIRE(*publisher.trustFiles() == next);

            // back to where it was stopped
            for (const auto& [file, old] :
                 {
                     std::pair{ "roots.json", &revoked.roots },
                     std::pair{ "trust.json", &revoked.json },
                     std::pair{ "trust.json.sig", &revoked.signature }
                 })
            {
                REQUIRE((*old == "" ? base::Fs::remove(dir.path() + "/" + file)
                                    : base::Fs::writeFileAtomic(dir.path() + "/" + file, *old)));
            }

            for (const auto& [file, done] : order)
            {
                REQUIRE(base::Fs::writeFileAtomic(dir.path() + "/" + file, *done));

                if (std::string(file) == name)
                {
                    break;
                }
            }
        }
    }

    // A fleet server is read like any other place, and written by nobody: it signs what it publishes.
    void theFleetServerPublishesByItself()
    {
        Bench bench;
        test::StaticHost host(bench.dir.path());

        REQUIRE(host.start());
        REQUIRE(base::Fs::makeDirs(bench.dir.path() + "/updates"));

        Destination to;
        to.kind = Destination::Kind::Server;

        REQUIRE(!to.problem().empty());
        to.server = Text::trimmed(host.baseUrl().toString());

        while (to.server.ends_with('/'))
        {
            to.server.pop_back();
        }

        UPDRAFT_COMPARE(to.problem(), std::string());
        REQUIRE(Destination::fromJson(to.toJson())->kind == Destination::Kind::Server);
        REQUIRE(Destination::fromJson(to.toJson())->server.empty()); // which one follows from where one is signed in

        const PolicyPublisher publisher(to, {});

        REQUIRE((publisher.current() && publisher.current()->json.empty())); // none yet

        const PolicyFile one = bench.next({}, "1.0.0");

        REQUIRE(base::Fs::writeFileAtomic(bench.dir.path() + "/updates/channels.json", one.json));
        REQUIRE(base::Fs::writeFileAtomic(bench.dir.path() + "/updates/channels.json.sig", one.signature));
        UPDRAFT_COMPARE(publisher.current()->json, one.json);
        UPDRAFT_COMPARE(publisher.current()->signature, one.signature);
        REQUIRE(Text::contains(publisher.publish(bench.next(one, "2.0.0"), bench.pub).why,
                               "approves and publishes by itself"));
        UPDRAFT_COMPARE(publisher.current()->json, one.json);
        host.failNext = 1;
        REQUIRE(!publisher.current()); // unreachable is not "none"
    }

    void changesAreMadeAsAWholeOrNotAtAll()
    {
        using publish::PolicyChanges;
        std::string why;

        const auto read = [&](const char* json)
        {
            return PolicyChanges::parse(*base::Json::parse(json), &why);
        };

        const auto two = read(
            R"([{"do":"promote","product":"app","channel":"stable","version":"2.0.0","rollout":5},{"do":"pin","product":"app","who":"host-group:it","version":"2.0.0"}])");

        REQUIRE_MESSAGE(two, why);
        UPDRAFT_COMPARE(two->describe(),
                        std::string("promote app 2.0.0 (channel stable, rollout 5); pin app host-group:it 2.0.0"));

        auto empty = publish::PolicyEditor::empty();

        UPDRAFT_COMPARE(two->apply(&empty), std::string());

        const std::string secret = base::Crypto::generateKeyPair().secretKey;
        const std::string before = empty.finish(secret, &why)->json;
        const auto half = read(
            R"([{"do":"rollout","product":"app","channel":"stable","rollout":50},{"do":"rollout","product":"nothing","channel":"stable","rollout":50}])");

        REQUIRE(!half->apply(&empty).empty());
        UPDRAFT_COMPARE((*base::Json::parse(empty.finish(secret, &why)->json))["products"].dump(),
                        (*base::Json::parse(before))["products"].dump());

        for (const char* bad :
        {
            "[]", "{}", "[1]", R"([{"do":"sign","text":"x"}])", R"([{"do":"unpin","product":"app"}])",
            R"([{"do":"unpin","product":"app","who":5}])",
            R"([{"do":"unpin","product":"app","who":"host-group:it","serial":9}])", R"([{"do":"expire","days":1.5}])"
        })
        {
            REQUIRE_MESSAGE((!read(bad) && !why.empty()), bad);
        }
    }
};

UPDRAFT_CASE(TstPolicyPublisher, itIsThereAndNobodysChangeIsTakenBack)
UPDRAFT_CASE(TstPolicyPublisher, aRevocationIsNotTakenBack)
UPDRAFT_CASE(TstPolicyPublisher, theFleetServerPublishesByItself)
UPDRAFT_CASE(TstPolicyPublisher, changesAreMadeAsAWholeOrNotAtAll)
UPDRAFT_CASE(TstPolicyPublisher, aCopyFollowsWhatIsPublished)
UPDRAFT_CASE(TstPolicyPublisher, whyItIsNotThere)
UPDRAFT_CASE(TstPolicyPublisher, aDestinationReadsBackOrIsRefused)
