// The fleet server fetches approved releases from GitHub into its update folder: which ones, what it never takes, what
// goes wrong on the way, and that its token stays with it. GitHub is support/FakeGitHub.h.
#include "ApprovalBench.h"
#include "support/CtlSession.h"
#include "support/FakeGitHub.h"
#include "support/Fetch.h"
#include "support/Process.h"
#include "support/TestCatalogue.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/model/InstallerSpec.h"
#include "updraft/publish/ManifestBuilder.h"

using namespace updraft;
using accounts::Role;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using publish::BuiltManifest;
using publish::ManifestBuilder;
using publish::ManifestInput;
using test::Fetch;
using test::TestCatalogue;

class TstReleaseFollower
{
    struct Bench : test::ApprovalBench
    {
        test::FakeGitHub github;
        TestCatalogue catalogue;
        std::string gina = fleet.person("gina", { "grant", "software" });
        std::chrono::milliseconds every{ std::chrono::hours(1) };

        Bench()
        {
            REQUIRE(github.start());
            trustAgain();
            offer("app", "acme/app");
            again();
        }

        void trustAgain() const
        {
            REQUIRE(Fs::writeFileAtomic(updates + "/trust.json", fleet.json()));
            REQUIRE(Fs::writeFileAtomic(updates + "/trust.json.sig", fleet.sig()));
        }

        void offer(const std::string& id, const std::string& repo) { grant(id, TestCatalogue::release(repo)); }

        void grant(const std::string& id, const Grant& g)
        {
            catalogue.offer(id, g, gina, Time::now());

            const auto [text, signature] = catalogue.next(gina, Time::now());

            REQUIRE(Fs::writeFileAtomic(updates + "/catalog.json", text));
            REQUIRE(Fs::writeFileAtomic(updates + "/catalog.json.sig", signature));
        }

        void again()
        {
            s.reset();
            follower.api = github.baseUrl().toString();
            follower.every = every;
            follower.pause = std::chrono::milliseconds(1);
            open();
        }

        static std::string bytes(std::size_t size, char with)
        {
            std::string out(size, with);

            for (std::size_t i = 0; i < size; i += 997)
            {
                out[i] = char(i / 997);
            }

            return out;
        }

        BuiltManifest manifest(const std::string& version, const std::string& content, const std::string& key,
                               const std::string& product = "app") const
        {
            const std::string file = dir.path() + "/" + product + "-" + version + ".msi";

            REQUIRE(Fs::writeFileAtomic(file, content));

            ManifestInput in;
            in.product = product;
            in.version = version;

            publish::ExternalInput input;
            input.platform = "windows-x64";
            input.file = file;
            input.installer.type = InstallerSpec::Type::Msi;

            in.externals.push_back(input);

            const auto built = ManifestBuilder::build(in, key);

            REQUIRE_MESSAGE(built, built.error().message);
            return *built;
        }

        void publish(const std::string& version, const std::string& key, std::size_t size = 5000)
        {
            const std::string content = bytes(size, version.back());

            approve(version, manifest(version, content, key));
            github.addAsset("acme", "app", "v" + version, "app-" + version + ".msi", content);
        }

        void approve(const std::string& version, const BuiltManifest& m)
        {
            github.addAsset("acme", "app", "v" + version, "manifest.json", m.json);
            github.addAsset("acme", "app", "v" + version, "manifest.json.sig", m.signature);
        }

        Json followed(const std::string& package = "app")
        {
            const Json all = s->call("GET", "/admin/releases", admin).body["followed"];
            for (const Json& one : all.array())
            {
                if (one["package"].asString() == package)
                {
                    return one;
                }
            }

            return {};
        }

        // Asks for a look and waits until it is over.
        Json check(const std::string& package = "app")
        {
            REQUIRE_EQ(post("/admin/releases/check", Json()).status, 200);
            UPDRAFT_TRY(!followed(package)["busy"].asBool(), 20000);
            return followed(package);
        }

        std::string has() // the versions of all products in the folder
        {
            std::string out;

            for (const Json& one : s->call("GET", "/admin/releases", admin).body["releases"].array())
            {
                CHECK(!one.contains("problem"));
                out += (out.empty() ? "" : " ") + one["product"].asString() + "-" + one["version"].asString();
            }

            return out;
        }

        std::string handedOut(const std::string& place) const
        {
            const auto answer = Fetch::run("GET", s->base() + "/updates/" + place, {}, {});

            return answer.status == 200 ? answer.body : std::string();
        }
    };

public:
    void firstTheNewestThenEachOne()
    {
        Bench bench;

        bench.check(); // the look with which it starts is over: between the two it would rightly take the first

        bench.publish("1.0.0", bench.alex);
        bench.publish("1.1.0", bench.alex, 200'000);

        const Json one = bench.check();

        CHECK_EQ(bench.has(), "app-1.1.0");
        CHECK_EQ(one["repository"].asString(), "acme/app");
        CHECK_EQ(one["newest"]["version"].asString(), "1.1.0");
        CHECK_EQ(one["newest"]["state"].asString(), "taken");
        CHECK_EQ(one["problem"].asString(), "");
        CHECK(!one["looked"].asString().empty());
        CHECK_EQ(bench.handedOut("releases/app/v1.1.0/app-1.1.0.msi"), Bench::bytes(200'000, '0'));
        CHECK(bench.recorded("release-followed", "acme/app"));

        bench.publish("1.2.0", bench.alex);
        bench.publish("1.3.0", bench.alex);
        bench.check();
        CHECK_EQ(bench.has(), "app-1.1.0 app-1.2.0 app-1.3.0");

        // nothing new: only the list is asked for
        const auto before = bench.github.requests().size();

        bench.check();
        CHECK_EQ(bench.github.requests().size(), before + 1);
    }

    void byItself()
    {
        Bench bench;

        bench.every = std::chrono::milliseconds(100);

        bench.again();
        bench.publish("1.0.0", bench.alex);
        UPDRAFT_TRY(bench.has() == "app-1.0.0", 10000);
        bench.publish("1.0.1", bench.alex);
        UPDRAFT_TRY(bench.has() == "app-1.0.0 app-1.0.1", 10000);
    }

    void severalProductsInOneRepository()
    {
        Bench bench;
        const std::string content = Bench::bytes(3000, 'n');
        const BuiltManifest notes = bench.manifest("5.0.0", content, bench.alex, "notes");

        bench.offer("notes", "acme/app");
        bench.publish("1.0.0", bench.alex);
        bench.github.addAsset("acme", "app", "notes-5", "notes.manifest.json", notes.json);
        bench.github.addAsset("acme", "app", "notes-5", "notes.manifest.json.sig", notes.signature);
        bench.github.addAsset("acme", "app", "notes-5", "notes-5.0.0.msi", content);
        bench.check();
        bench.check("notes");
        CHECK_EQ(bench.has(), "app-1.0.0 notes-5.0.0"); // under its version, whatever the tag on GitHub is
        CHECK_EQ(bench.handedOut("releases/notes/v5.0.0/notes-5.0.0.msi"), content);
        CHECK_EQ(bench.followed("notes")["newest"]["version"].asString(), "5.0.0");
    }

    void whatNobodyApproved()
    {
        Bench bench;
        const std::string stranger = bench.fleet.person("sam", { "policy" }); // no right for releases

        bench.trustAgain();
        bench.publish("1.0.0", bench.alex);
        bench.github.addAsset("acme", "app", "v1.1.0", "app.zip", "a plain release of a project");
        bench.publish("1.2.0", stranger);

        Json one = bench.check();

        CHECK_EQ(bench.has(), "app-1.0.0"); // the newest that counts
        CHECK_EQ(one["newest"]["state"].asString(), "refused");
        CHECK(Text::contains(one["newest"]["why"].asString(), "Machines would refuse"));

        // nothing of its package was fetched, and it isn't judged again for nothing
        const auto asked = bench.github.requestsMatching("/repos/acme/app/releases/assets/").size() +
                           bench.github.requestsMatching("/dl/").size();

        bench.every = std::chrono::milliseconds(50);
        bench.again();
        UPDRAFT_TRY(bench.followed().contains("looked"), 10000);
        test::Wait::wait(200);
        CHECK_EQ(bench.github.requestsMatching("/repos/acme/app/releases/assets/").size() +
                     bench.github.requestsMatching("/dl/").size(),
                 asked);

        // approved after all, by somebody who may
        const BuiltManifest right = bench.manifest("1.2.0", Bench::bytes(5000, '0'), bench.alex);

        bench.github.replaceAsset("acme", "app", "v1.2.0", "manifest.json", right.json);
        bench.github.replaceAsset("acme", "app", "v1.2.0", "manifest.json.sig", right.signature);
        UPDRAFT_TRY(bench.has() == "app-1.0.0 app-1.2.0", 10000);
    }

    void aReleaseThatIsNotCompleteYet()
    {
        Bench bench;
        const std::string content = Bench::bytes(4000, '1');

        bench.publish("1.0.0", bench.alex);
        bench.check();
        bench.github.addRelease("acme", "app", "v1.1.0");

        Json one = bench.check();

        CHECK_EQ(one["newest"]["state"].asString(), "waiting");
        bench.approve("1.1.0", bench.manifest("1.1.0", content, bench.alex));
        one = bench.check();
        CHECK_EQ(one["newest"]["state"].asString(), "waiting");
        CHECK(Text::contains(one["newest"]["why"].asString(), "app-1.1.0.msi"));
        CHECK_EQ(bench.has(), "app-1.0.0");
        bench.github.addAsset("acme", "app", "v1.1.0", "app-1.1.0.msi", content);
        CHECK_EQ(bench.check()["newest"]["state"].asString(), "taken");
        CHECK_EQ(bench.has(), "app-1.0.0 app-1.1.0");
    }

    void anotherProductAndOtherBytes()
    {
        Bench bench;
        const std::string content = Bench::bytes(4000, '1');

        bench.approve("2.0.0", bench.manifest("2.0.0", content, bench.alex, "other"));

        Json one = bench.check();

        CHECK(Text::contains(one["newest"]["why"].asString(), "other"));
        CHECK_EQ(one["newest"]["state"].asString(), "refused");

        // as large as it should be, with another content
        bench.approve("2.1.0", bench.manifest("2.1.0", content, bench.alex));
        bench.github.addAsset("acme", "app", "v2.1.0", "app-2.1.0.msi", Bench::bytes(4000, '2'));
        one = bench.check();
        CHECK_EQ(one["newest"]["state"].asString(), "refused");
        CHECK(Text::contains(one["newest"]["why"].asString(), "not what was approved"));
        CHECK_EQ(bench.has(), "");
        CHECK(!Fs::existsAny(bench.updates + "/releases/app"));
    }

    // The same version once more, under another tag and with another content.
    void aPublishedVersionStays()
    {
        Bench bench;
        const std::string other = Bench::bytes(4000, 'z');
        const BuiltManifest again = bench.manifest("1.0.0", other, bench.alex);

        bench.publish("1.0.0", bench.alex);
        bench.check();
        bench.github.addAsset("acme", "app", "again", "manifest.json", again.json);
        bench.github.addAsset("acme", "app", "again", "manifest.json.sig", again.signature);
        bench.github.addAsset("acme", "app", "again", "app-1.0.0.msi", other);
        CHECK_EQ(bench.check()["newest"]["state"].asString(), "refused");
        CHECK_EQ(bench.handedOut("releases/app/v1.0.0/app-1.0.0.msi"), Bench::bytes(5000, '0'));
    }

    void whatWasRemovedStaysAway()
    {
        Bench bench;

        bench.publish("1.0.0", bench.alex);
        bench.check();
        REQUIRE_EQ(bench.s->call("DELETE", "/admin/releases/app/v1.0.0", bench.admin).status, 200);

        const Json one = bench.check();

        CHECK_EQ(bench.has(), "");
        CHECK_EQ(one["newest"]["state"].asString(), "removed");
        bench.publish("1.1.0", bench.alex);
        bench.check();
        CHECK_EQ(bench.has(), "app-1.1.0");
    }

    void onlyWhatAGrantNames()
    {
        Bench bench;

        bench.check(); // the look with which it starts is over

        const auto before = bench.github.requests().size();

        bench.publish("1.0.0", bench.alex);
        bench.offer("app", ""); // uploaded
        REQUIRE_EQ(bench.post("/admin/releases/check", Json()).status, 200);
        test::Wait::wait(150);
        CHECK(bench.followed().isNull());

        bench.grant("app", Grant()); // withdrawn
        REQUIRE_EQ(bench.post("/admin/releases/check", Json()).status, 200);
        test::Wait::wait(150);
        CHECK_EQ(bench.github.requests().size(), before);

        // by somebody who may not give one
        const std::string gina = bench.gina;

        bench.gina = bench.alex;
        bench.offer("app", "acme/app");
        bench.gina = gina;
        REQUIRE_EQ(bench.post("/admin/releases/check", Json()).status, 200);
        test::Wait::wait(150);
        CHECK_EQ(bench.github.requests().size(), before);
        CHECK_EQ(bench.has(), "");
    }

    void aBadLine()
    {
        Bench bench;

        bench.publish("1.0.0", bench.alex, 300'000);
        bench.github.dropDlAfter = 100'000;
        bench.check();
        CHECK_EQ(bench.has(), "app-1.0.0"); // the piece was asked for again

        bench.publish("1.1.0", bench.alex);
        bench.github.failNext = 1;

        Json one = bench.check();

        CHECK(Text::contains(one["problem"].asString(), "GitHub"));
        CHECK_EQ(bench.has(), "app-1.0.0");
        one = bench.check();
        CHECK_EQ(one["problem"].asString(), "");
        CHECK_EQ(bench.has(), "app-1.0.0 app-1.1.0");
    }

    void aLimitIsKept()
    {
        Bench bench;

        bench.publish("1.0.0", bench.alex);
        bench.github.rateLimitRemaining = 0;
        CHECK(Text::contains(bench.check()["problem"].asString(), "no more requests"));

        const auto asked = bench.github.requests().size();

        bench.check();
        CHECK_EQ(bench.github.requests().size(), asked); // not even when somebody asks

        // with a token there is another limit
        bench.github.rateLimitRemaining = 5000;
        REQUIRE_EQ(bench.s->call("PUT", "/admin/releases/source", bench.admin, Json().set("token", "made-up")).status,
                   200);
        UPDRAFT_TRY(bench.has() == "app-1.0.0", 10000);
    }

    void noRoom()
    {
        Bench bench;

        bench.repository.limit = 100'000;

        bench.again();
        bench.publish("1.0.0", bench.alex, 200'000);

        const Json one = bench.check();

        CHECK(Text::contains(one["problem"].asString(), "no room"));

        for (const auto& request : bench.github.requestsMatching("/dl/"))
        {
            CHECK(!request.headers.contains("range")); // the manifest and its signature, nothing else
        }
    }

    void aServerThatEndsGoesOnLater()
    {
        Bench bench;

        bench.s.reset();
        bench.publish("1.0.0", bench.alex, 9'000'000); // three pieces
        bench.github.throttleBytesPerSec = 8'000'000;
        bench.again();
        UPDRAFT_TRY(bench.followed()["coming"]["have"].asInt() > 0, 10000);
        CHECK_EQ(bench.followed()["coming"]["version"].asString(), "1.0.0");
        CHECK_EQ(bench.followed()["coming"]["size"].asInt(), 9'000'000);

        const auto started = std::chrono::steady_clock::now();

        bench.s.reset();
        CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(5));
        CHECK(!Fs::existsAny(bench.updates + "/releases/app"));
        bench.github.throttleBytesPerSec = 0;
        bench.again();
        bench.check();

        const auto isFirstPiece = [](const auto& request)
        {
            const auto range = request.headers.find("range");

            return range != request.headers.end() && range->second.starts_with("bytes=0-");
        };

        CHECK_EQ(std::ranges::count_if(bench.github.requestsMatching("/dl/"), isFirstPiece), 1); // what was there stays
        CHECK_EQ(bench.has(), "app-1.0.0");
        CHECK_EQ(bench.handedOut("releases/app/v1.0.0/app-1.0.0.msi"), Bench::bytes(9'000'000, '0'));
    }

    void theTokenStaysHere()
    {
        Bench bench;
        const std::string token = "made-up-for-this-test";

        bench.github.requiredToken = token;

        bench.github.setPrivate("acme/app", true);
        bench.publish("1.0.0", bench.alex);
        CHECK(Text::contains(bench.check()["problem"].asString(), "needs a token"));

        const auto put = [&](const std::string& text)
        {
            return bench.s->call("PUT", "/admin/releases/source", bench.admin, Json().set("token", text));
        };

        CHECK_EQ(put("two words").status, 400);
        CHECK_EQ(put("line\nbreak").status, 400);
        REQUIRE_EQ(put("wrong").status, 200);
        CHECK(Text::contains(bench.check()["problem"].asString(), "refused the token"));

        const auto answer = put(token);

        REQUIRE_EQ(answer.status, 200);
        CHECK(answer.body["token_set"].asBool());
        bench.check();
        CHECK_EQ(bench.has(), "app-1.0.0");

        // to the API only, not to where the files are
        for (const auto& request : bench.github.requestsMatching("/dl/"))
        {
            CHECK(!request.headers.contains("authorization"));
        }

        for (const char* place : { "/admin/releases", "/admin/releases/source", "/admin/audit?limit=200" })
        {
            CHECK(!Text::contains(bench.s->call("GET", place, bench.admin).body.dump(), token));
        }

        CHECK(bench.recorded("release-token", "ada"));

        // an operator may ask for a look, and no more
        bench.s->add("olga", Role::Operator);

        const std::string olga = bench.s->token("olga");

        CHECK_EQ(bench.s->call("POST", "/admin/releases/check", olga, Json()).status, 200);
        CHECK_EQ(bench.s->call("GET", "/admin/releases/source", olga).status, 403);
        CHECK_EQ(bench.s->call("PUT", "/admin/releases/source", olga, Json().set("token", "")).status, 403);
        CHECK(!put("").body["token_set"].asBool());
    }

    void onTheCommandLine()
    {
        Bench bench;

        const auto run = [&](std::vector<std::string> args)
        {
            test::CtlSession::use(bench.admin);

            test::Process process;

            process.start(UPDRAFTCTL_EXE, args);
            REQUIRE(process.waitForFinished(60000));
            return std::pair(process.exitCode(), process.readAllStandardOutput() + process.readAllStandardError());
        };

        const auto releases = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), { "fleet", "releases", "--server", bench.s->base() });
            return run(args);
        };

        const auto token = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), { "fleet", "github-token", "--server", bench.s->base() });
            return run(args);
        };

        CHECK(Text::contains(releases({ "--check" }).second, "app  acme/app\n    no release yet"));
        bench.publish("1.0.0", bench.alex);

        const auto looked = releases({ "--check" });

        CHECK_EQ(looked.first, 0);
        CHECK(Text::contains(looked.second, "app 1.0.0\n"));
        CHECK(Text::contains(looked.second, "1.0.0 is in the library"));

        const std::string file = bench.dir.path() + "/token";

        REQUIRE(Fs::writeFileAtomic(file, "made-up-for-this-test\n"));
        CHECK_EQ(token({ "--token-file", file }).second, "saved on the server\n");
        CHECK(bench.s->call("GET", "/admin/releases/source", bench.admin).body["token_set"].asBool());
        CHECK_EQ(token({ "--token-file", file, "--forget" }).first, 2);
        CHECK_EQ(token({ "--forget" }).second, "removed\n");
        CHECK(!bench.s->call("GET", "/admin/releases/source", bench.admin).body["token_set"].asBool());
    }

    void whereItMayGo()
    {
        for (const char* good : { "https://api.github.com", "https://ghe.example.com/api/v3", "http://127.0.0.1:8080" })
        {
            CHECK_EQ(ReleaseFollower::problem({ good }), "");
        }

        for (const char* bad : { "http://ghe.example.com", "", "https://me:secret@ghe.example.com", "file:///etc" })
        {
            CHECK(!ReleaseFollower::problem({ bad }).empty());
        }
    }
};

UPDRAFT_CASE(TstReleaseFollower, firstTheNewestThenEachOne)
UPDRAFT_CASE(TstReleaseFollower, byItself)
UPDRAFT_CASE(TstReleaseFollower, severalProductsInOneRepository)
UPDRAFT_CASE(TstReleaseFollower, whatNobodyApproved)
UPDRAFT_CASE(TstReleaseFollower, aReleaseThatIsNotCompleteYet)
UPDRAFT_CASE(TstReleaseFollower, anotherProductAndOtherBytes)
UPDRAFT_CASE(TstReleaseFollower, aPublishedVersionStays)
UPDRAFT_CASE(TstReleaseFollower, whatWasRemovedStaysAway)
UPDRAFT_CASE(TstReleaseFollower, onlyWhatAGrantNames)
UPDRAFT_CASE(TstReleaseFollower, aBadLine)
UPDRAFT_CASE(TstReleaseFollower, aLimitIsKept)
UPDRAFT_CASE(TstReleaseFollower, noRoom)
UPDRAFT_CASE(TstReleaseFollower, aServerThatEndsGoesOnLater)
UPDRAFT_CASE(TstReleaseFollower, theTokenStaysHere)
UPDRAFT_CASE(TstReleaseFollower, onTheCommandLine)
UPDRAFT_CASE(TstReleaseFollower, whereItMayGo)
