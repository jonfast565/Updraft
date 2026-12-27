// Publishing a signed policy to a folder and to GitHub (a stand-in): it is there, read back, or the reason is said; nobody
// else's change is ever taken back.
#include "FakeGitHub.h"
#include "Files.h"
#include "StaticHost.h"
#include "Test.h"
#include "TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/publish/PolicyEditor.h"
#include "TestFleet.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyPublisher.h"

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Text;
using publish::Destination;
using publish::PolicyFile;
using publish::PolicyPublisher;

namespace
{

struct Bench
{
    test::TempDir dir;
    test::FakeGitHub gh;
    Crypto::KeyPair keys = Crypto::generateKeyPair();
    Trust pub; // whose signatures the machines accept
    Destination folder, github;

    static Trust with(const Crypto::KeyPair& k)
    {
        test::TestFleet f;
        f.enter("pat", Account::Kind::Person, { Right::kPolicy }, "Pat", k);
        return f.trust();
    }

    Bench()
    {
        pub = with(keys);
        REQUIRE(gh.start());
        gh.requiredToken = "t0ken";
        folder.kind = Destination::Kind::Folder;
        folder.folder = dir.path();
        github.kind = Destination::Kind::GitHub;
        github.repo = "acme/policy";
        github.api = Text::trimmed(gh.baseUrl().toString());

        while (github.api.ends_with('/'))
        {
            github.api.pop_back();
        }
    }

    // The next edit of `from`: another target for the product.
    PolicyFile next(const PolicyFile& from, const std::string& version) const
    {
        auto e = publish::PolicyEditor::parse(from.json);
        REQUIRE(e);
        REQUIRE(e->promote("acme-app", "stable", version).empty());
        const auto s = e->finish(keys.secretKey, nullptr);
        REQUIRE(s);
        return { s->json, s->signature };
    }
};

}

class TstPolicyPublisher
{
public:
    void itIsThereAndNobodysChangeIsTakenBack()
    {
        Bench b;
        for (const Destination& d : { b.folder, b.github })
        {
            const PolicyPublisher p(d, "t0ken");
            const PolicyFile one = b.next({}, "1.0.0"), two = b.next(one, "2.0.0"), rival = b.next(one, "3.0.0"),
                             three = b.next(two, "4.0.0");
            REQUIRE((p.current() && p.current()->json.empty()));
            UPDRAFT_COMPARE(p.check(one), std::string());
            UPDRAFT_COMPARE(p.publish(one, b.pub).why, std::string());
            UPDRAFT_COMPARE(p.current()->json, one.json);
            UPDRAFT_COMPARE(p.current()->signature, one.signature);
            UPDRAFT_COMPARE(p.publish(one, b.pub).why, std::string()); // again is no harm
            UPDRAFT_COMPARE(p.check(one), std::string());
            REQUIRE(Text::contains(p.check(two), "is not the published one")); // ahead, or another policy altogether
            UPDRAFT_COMPARE(p.publish(rival, b.pub).why, std::string());       // a colleague was first
            REQUIRE(Text::contains(p.check(two), "another one than yours"));
            REQUIRE(Text::contains(p.publish(two, b.pub).why, "another one than yours"));
            REQUIRE(Text::contains(p.publish(one, b.pub).why, "newer than yours"));
            UPDRAFT_COMPARE(p.current()->json, rival.json);
            const auto stranger = Crypto::generateKeyPair();
            REQUIRE(Text::contains(p.publish(three, Bench::with(stranger)).why, "Machines would refuse this policy"));
            REQUIRE(Text::contains(p.publish({ three.json + " ", three.signature }, b.pub).why,
                                   "Machines would refuse this policy"));
        }
    }

    void aCopyFollowsWhatIsPublished()
    {
        Bench b;
        const PolicyPublisher p(b.github, "t0ken");
        const std::string copy = b.dir.filePath("copies/acme/channels.json");
        bool changed = true;
        REQUIRE(Text::contains(p.bringUpToDate(copy, &changed), "Nothing is published"));
        const PolicyFile one = b.next({}, "1.0.0"), two = b.next(one, "2.0.0"), three = b.next(two, "3.0.0");
        REQUIRE(p.publish(two, b.pub).why.empty());
        REQUIRE((p.bringUpToDate(copy, &changed).empty() && changed));
        UPDRAFT_COMPARE(PolicyFile::read(copy, nullptr)->json, two.json);
        REQUIRE((p.bringUpToDate(copy, &changed).empty() && !changed));
        REQUIRE(three.write(copy, nullptr)); // signed here, not published yet: kept
        REQUIRE((p.bringUpToDate(copy, &changed).empty() && !changed));
        REQUIRE(one.write(copy, nullptr));
        REQUIRE((p.bringUpToDate(copy, &changed).empty() && changed));
    }

    void whyItIsNotThere()
    {
        Bench b;
        const PolicyFile one = b.next({}, "1.0.0");
        REQUIRE(Text::contains(PolicyPublisher(b.github, "wrong").publish(one, b.pub).why, "bad or missing token"));

        for (const auto& r : b.gh.requests())
        {
            REQUIRE(!Text::contains(r.body, "t0ken"));
        }

        Destination gone = b.folder;
        gone.folder = b.dir.filePath("not-mounted");
        REQUIRE(Text::contains(PolicyPublisher(gone, {}).publish(one, b.pub).why,
                               "The folder is not there")); // an unplugged disk is not made up
        REQUIRE(!Fs::existsAny(gone.folder));
        b.gh.failNext = 50;
        REQUIRE(!PolicyPublisher(b.github, "t0ken").publish(one, b.pub).why.empty());
        b.gh.failNext = 0;
        // half of it: the document without its signature. The next try completes it.
        b.gh.setFile("acme", "policy", "channels.json", one.json);
        UPDRAFT_COMPARE(PolicyPublisher(b.github, "t0ken").publish(one, b.pub).why, std::string());
        UPDRAFT_COMPARE(b.gh.fileData("acme", "policy", "channels.json.sig"), one.signature);
    }

    void aDestinationReadsBackOrIsRefused()
    {
        Bench b;

        for (const Destination& d : { Destination(), b.folder, b.github })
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

        REQUIRE(bad(b.folder,
                    [](Destination& d)
                    {
                        d.path = "../elsewhere.json";
                    }));
        REQUIRE(bad(b.folder,
                    [](Destination& d)
                    {
                        d.folder.clear();
                    }));
        REQUIRE(bad(b.github,
                    [](Destination& d)
                    {
                        d.repo = "acme";
                    }));
        REQUIRE(bad(b.github,
                    [](Destination& d)
                    {
                        d.api = "http://ghe.example/api/v3";
                    })); // the token would go in clear
        REQUIRE(!Destination::fromJson(base::Json().set("kind", "ftp")));
    }

    // Two edits of an old copy have the higher number, and would bring back whoever was revoked in between.
    void aRevocationIsNotTakenBack()
    {
        test::TempDir dir;
        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = dir.path();
        const PolicyPublisher p(to, {});
        test::TestFleet f;
        f.person("alex", { "release" });
        f.person("eve", { "release" });
        const auto files = [&]
        {
            return publish::TrustFiles
            {
                f.json(),
                f.sig(),
                f.roots()
            };
        };

        const auto first = files();
        UPDRAFT_COMPARE(p.publishTrust(first, {}), std::string());
        const auto with = f.file.accounts;
        f.file.accounts.pop_back();
        f.file.serial = 2;
        const auto revoked = files();
        UPDRAFT_COMPARE(p.publishTrust(revoked, first), std::string());
        UPDRAFT_COMPARE(p.publishTrust(revoked, first), std::string()); // again: it is there
        f.file.accounts = with;
        f.file.serial = 9;
        REQUIRE(Text::contains(p.publishTrust(files(), first), "Somebody else changed the trust file"));
        REQUIRE(p.trustFiles()->json == revoked.json);
        // a new root, stopped after each of its files: the same again goes on from there
        f.file.accounts.pop_back();
        f.file.serial = 3;
        f.changeRoot();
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
            const auto now = p.trustFiles();
            Trust machine = certs::Certificate::trustIn(f.root.front());
            std::string why;
            machine.take(revoked.json, revoked.signature, &why);
            machine.take(now->json, now->signature, &why, now->roots);
            const bool all = *now == next;
            REQUIRE((machine.serial() == (all ? 3 : 2) &&
                     machine.root() == f.root[all ? 1 : 0].key())); // nobody moves half way
            UPDRAFT_COMPARE(p.publishTrust(next, revoked), std::string());
            REQUIRE(*p.trustFiles() == next);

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
        Bench b;
        test::StaticHost host(b.dir.path());
        REQUIRE(host.start());
        REQUIRE(base::Fs::makeDirs(b.dir.path() + "/updates"));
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
        const PolicyPublisher p(to, {});
        REQUIRE((p.current() && p.current()->json.empty())); // none yet
        const PolicyFile one = b.next({}, "1.0.0");
        REQUIRE(base::Fs::writeFileAtomic(b.dir.path() + "/updates/channels.json", one.json));
        REQUIRE(base::Fs::writeFileAtomic(b.dir.path() + "/updates/channels.json.sig", one.signature));
        UPDRAFT_COMPARE(p.current()->json, one.json);
        UPDRAFT_COMPARE(p.current()->signature, one.signature);
        REQUIRE(Text::contains(p.publish(b.next(one, "2.0.0"), b.pub).why, "approves and publishes by itself"));
        UPDRAFT_COMPARE(p.current()->json, one.json);
        host.failNext = 1;
        REQUIRE(!p.current()); // unreachable is not "none"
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
        auto e = publish::PolicyEditor::empty();
        UPDRAFT_COMPARE(two->apply(&e), std::string());
        const std::string secret = base::Crypto::generateKeyPair().secretKey, before = e.finish(secret, &why)->json;
        const auto half = read(
            R"([{"do":"rollout","product":"app","channel":"stable","rollout":50},{"do":"rollout","product":"nothing","channel":"stable","rollout":50}])");
        REQUIRE(!half->apply(&e).empty());
        UPDRAFT_COMPARE((*base::Json::parse(e.finish(secret, &why)->json))["products"].dump(),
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
