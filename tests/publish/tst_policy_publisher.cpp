// Publishing a signed policy to a folder and to GitHub (a stand-in): it is there, read back, or the reason is said; nobody
// else's change is ever taken back.
#include "FakeGitHub.h"
#include "Files.h"
#include "Test.h"
#include "TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyPublisher.h"

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Text;
using publish::Destination;
using publish::PolicyFile;
using publish::PolicyPublisher;

namespace {
struct Bench {
    test::TempDir dir;
    test::FakeGitHub gh;
    Crypto::KeyPair keys = Crypto::generateKeyPair();
    Trust pub;   // whose signatures the machines accept
    Destination folder, github;

    static Trust with(const Crypto::KeyPair &k)
    {
        test::TestFleet f;
        f.enter("pat", Account::Kind::Person, {Right::kPolicy}, "Pat", k);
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
        while (github.api.ends_with('/')) github.api.pop_back();
    }
    // The next edit of `from`: another target for the product.
    PolicyFile next(const PolicyFile &from, const std::string &version) const
    {
        auto e = publish::PolicyEditor::parse(from.json);
        REQUIRE(e);
        REQUIRE(e->promote("acme-app", "stable", version).empty());
        const auto s = e->finish(keys.secretKey, nullptr);
        REQUIRE(s);
        return {s->json, s->signature};
    }
};
}

class TstPolicyPublisher {
public:
    void itIsThereAndNobodysChangeIsTakenBack()
    {
        Bench b;
        for (const Destination &d : {b.folder, b.github}) {
            const PolicyPublisher p(d, "t0ken");
            const PolicyFile one = b.next({}, "1.0.0"), two = b.next(one, "2.0.0"), rival = b.next(one, "3.0.0"), three = b.next(two, "4.0.0");
            REQUIRE((p.current() && p.current()->json.empty()));
            UPDRAFT_COMPARE(p.check(one), std::string());
            UPDRAFT_COMPARE(p.publish(one, b.pub).why, std::string());
            UPDRAFT_COMPARE(p.current()->json, one.json);
            UPDRAFT_COMPARE(p.current()->signature, one.signature);
            UPDRAFT_COMPARE(p.publish(one, b.pub).why, std::string());          // again is no harm
            UPDRAFT_COMPARE(p.check(one), std::string());
            REQUIRE(Text::contains(p.check(two), "is not the published one"));   // ahead, or another policy altogether
            UPDRAFT_COMPARE(p.publish(rival, b.pub).why, std::string());        // a colleague was first
            REQUIRE(Text::contains(p.check(two), "another one than yours"));
            REQUIRE(Text::contains(p.publish(two, b.pub).why, "another one than yours"));
            REQUIRE(Text::contains(p.publish(one, b.pub).why, "newer than yours"));
            UPDRAFT_COMPARE(p.current()->json, rival.json);
            const auto stranger = Crypto::generateKeyPair();
            REQUIRE(Text::contains(p.publish(three, Bench::with(stranger)).why, "Machines would refuse this policy"));
            REQUIRE(Text::contains(p.publish({three.json + " ", three.signature}, b.pub).why, "Machines would refuse this policy"));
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
        REQUIRE(three.write(copy, nullptr));                                  // signed here, not published yet: kept
        REQUIRE((p.bringUpToDate(copy, &changed).empty() && !changed));
        REQUIRE(one.write(copy, nullptr));
        REQUIRE((p.bringUpToDate(copy, &changed).empty() && changed));
    }

    void whyItIsNotThere()
    {
        Bench b;
        const PolicyFile one = b.next({}, "1.0.0");
        REQUIRE(Text::contains(PolicyPublisher(b.github, "wrong").publish(one, b.pub).why, "bad or missing token"));
        for (const auto &r : b.gh.requests()) REQUIRE(!Text::contains(r.body, "t0ken"));
        Destination gone = b.folder;
        gone.folder = b.dir.filePath("not-mounted");
        REQUIRE(Text::contains(PolicyPublisher(gone, {}).publish(one, b.pub).why, "The folder is not there"));   // an unplugged disk is not made up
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
        for (const Destination &d : {Destination(), b.folder, b.github}) {
            const auto back = Destination::fromJson(d.toJson());
            REQUIRE(back);
            UPDRAFT_COMPARE(back->toJson().dump(), d.toJson().dump());
        }
        const auto bad = [](Destination d, auto change) { change(d); return !d.problem().empty() && !Destination::fromJson(d.toJson()); };
        REQUIRE(bad(b.folder, [](Destination &d) { d.path = "../elsewhere.json"; }));
        REQUIRE(bad(b.folder, [](Destination &d) { d.folder.clear(); }));
        REQUIRE(bad(b.github, [](Destination &d) { d.repo = "acme"; }));
        REQUIRE(bad(b.github, [](Destination &d) { d.api = "http://ghe.example/api/v3"; }));   // the token would go in clear
        REQUIRE(!Destination::fromJson(base::Json().set("kind", "ftp")));
    }
};

UPDRAFT_CASE(TstPolicyPublisher, itIsThereAndNobodysChangeIsTakenBack)
UPDRAFT_CASE(TstPolicyPublisher, aCopyFollowsWhatIsPublished)
UPDRAFT_CASE(TstPolicyPublisher, whyItIsNotThere)
UPDRAFT_CASE(TstPolicyPublisher, aDestinationReadsBackOrIsRefused)
