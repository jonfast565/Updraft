// An agent that goes by Updraft's own fleet: with a token, without one, and when it joins another fleet.
#include "TrustFileMachine.h"
#include "updraft/agent/Enrollment.h"
#include "updraft/agent/HomeUpdates.h"

using base::Fs;
using base::Json;

class TstHomeUpdates
{
    static constexpr const char* kToken = "tok";

    struct Home
    {
        TrustFileMachine machine;

        bool init()
        {
            if (!machine.init())
            {
                return false;
            }

            const std::string root = machine.f.fleet.root.front().text();

            machine.cfg.home = HomeFleet({ "acme/policy", machine.cfg.policyRef, root });
            machine.cfg.file = machine.f.root + "/agent.json";
            machine.cfg.github.filesBase = machine.f.gh.baseUrl().toString() + "/raw";
            machine.f.gh.requiredToken = kToken;
            machine.f.publish("1.0.0", machine.packages["1.0.0"]);
            machine.f.setPolicy(1, "1.0.0");
            return Fs::writeFileAtomic(machine.cfg.file, machine.cfg.home.config(true, kToken).dump(),
                                       Fs::Access::Private);
        }

        void setPrivate(bool on)
        {
            machine.f.gh.setPrivate("acme/policy", on);
            machine.f.gh.setPrivate("acme/app", on);
        }

        bool hasToken() const
        {
            return Json::parse(Fs::readFile(machine.cfg.file, 1 << 20).value_or(""))
                .value_or(Json())
                .contains("github_token");
        }

        std::string trouble() const { return machine.engine->status()["lastCheckError"].asString(); }
    };

public:
    void privateWithAToken()
    {
        Home home;

        REQUIRE(home.init());
        home.setPrivate(true);
        home.machine.start();
        home.machine.check();
        UPDRAFT_COMPARE(home.machine.installed(), std::string("1.0.0"));
        REQUIRE(home.hasToken());
    }

    // Updraft's own releases hold all its programs: each has a manifest called after it, and manifest.json is
    // another's.
    void aReleaseWithSeveralProducts()
    {
        Home home;

        REQUIRE(home.init());

        Fixture& f = home.machine.f;
        f.manifestName = "acme-app.manifest.json";

        f.publish("2.0.0", home.machine.packages["2.0.0"]);
        f.gh.addAsset("acme", "app", "v2.0.0", "manifest.json", "{}");
        f.gh.addAsset("acme", "app", "v2.0.0", "manifest.json.sig", "{}");
        f.setPolicy(2, "2.0.0");
        home.machine.start();
        home.machine.check();
        UPDRAFT_COMPARE(home.machine.installed(), std::string("2.0.0"));
    }

    void aTokenThatIsRefused()
    {
        Home home;

        REQUIRE(home.init());
        home.setPrivate(true);
        home.machine.cfg.github.token = "old";
        home.machine.start();
        home.machine.check();
        REQUIRE((home.machine.installed().empty() && home.hasToken()));
        REQUIRE_MESSAGE(base::Text::contains(home.trouble(), "token"), home.trouble());
    }

    // The token goes when it isn't needed any more, and nothing but the search for a release counts for the limit.
    void whenItBecomesPublic()
    {
        Home home;

        REQUIRE(home.init());
        home.machine.start();
        home.machine.check();
        UPDRAFT_COMPARE(home.machine.installed(), std::string("1.0.0"));
        REQUIRE(!home.hasToken());

        for (const auto& request : home.machine.f.gh.requests())
        {
            REQUIRE_MESSAGE(!request.headers.contains("authorization"), request.target);
        }

        UPDRAFT_COMPARE(home.machine.f.gh.requestsMatching("/repos/").size(), std::size_t(1));
    }

    // A refused token is no reason to stop once everybody may read; no waiting for the next day.
    void publicWithAnOldToken()
    {
        Home home;

        REQUIRE(home.init());
        home.setPrivate(true);
        home.machine.start();
        home.machine.check();
        REQUIRE(home.hasToken());
        home.setPrivate(false);
        home.machine.f.gh.requiredToken = "another";
        home.machine.f.publish("2.0.0", home.machine.packages["2.0.0"]);
        home.machine.f.setPolicy(2, "2.0.0");
        home.machine.check();
        UPDRAFT_COMPARE(home.machine.installed(), std::string("2.0.0"));
        REQUIRE(!home.hasToken());
    }

    void privateAgainKeepsWhatIsInstalled()
    {
        Home home;

        REQUIRE(home.init());
        home.machine.start();
        home.machine.check();
        home.setPrivate(true);
        home.machine.check();
        UPDRAFT_COMPARE(home.machine.installed(), std::string("1.0.0"));
        REQUIRE_MESSAGE(base::Text::contains(home.trouble(), "private"), home.trouble());
    }

    void aFleetsOwnTokenIsNotTouched()
    {
        Home home;

        REQUIRE(home.init());
        home.machine.cfg.home = HomeFleet({ "else/where", "updates", home.machine.cfg.home.place().root });
        home.machine.start();
        home.machine.check();
        UPDRAFT_COMPARE(home.machine.installed(), std::string("1.0.0"));
        REQUIRE(home.hasToken());
    }

    // The next fleet starts at its own numbers, which are lower here.
    void anotherFleetTakesItsPlace()
    {
        Home home;

        REQUIRE(home.init());
        home.machine.f.setPolicy(9, "1.0.0");
        home.machine.start();
        home.machine.check();
        UPDRAFT_COMPARE(home.machine.policy(), std::int64_t(9));
        home.machine.engine.reset();

        home.machine.f.fleet = Fixture::makeFleet(home.machine.f.publisher);
        home.machine.f.setPolicy(1, "1.0.0");
        home.machine.cfg.rootCertificate = home.machine.f.fleet.root.front().der();
        home.machine.start();
        REQUIRE((home.machine.policy() == 0 && home.machine.trusts() == 0));
        home.machine.check();
        UPDRAFT_COMPARE(home.machine.policy(), std::int64_t(1));
    }

    void joiningReplacesOnlyTheBuiltInRoot()
    {
        Home home;

        REQUIRE(home.init());

        const auto other = Fixture::makeFleet(home.machine.f.publisher);
        Enrollment::Request request;
        request.config = home.machine.cfg.file;
        request.server = "https://fleet.example.org";
        request.root = other.root.front().pem();
        request.code = "ABCD-EFGH";
        std::string why;

        REQUIRE((!Enrollment::prepare(request, &why) && home.hasToken())); // a fleet like any other
        request.home = home.machine.cfg.home;
        REQUIRE_MESSAGE(Enrollment::prepare(request, &why), why);

        const Json now = Json::parse(Fs::readFile(request.config, 1 << 20).value_or("")).value_or(Json());

        UPDRAFT_COMPARE(now["root_certificate"].asString(), other.root.front().text());
        REQUIRE((!home.hasToken() && !now.contains("policy_repo") && now.contains("source")));
    }
};

UPDRAFT_CASE(TstHomeUpdates, privateWithAToken)
UPDRAFT_CASE(TstHomeUpdates, aReleaseWithSeveralProducts)
UPDRAFT_CASE(TstHomeUpdates, aTokenThatIsRefused)
UPDRAFT_CASE(TstHomeUpdates, whenItBecomesPublic)
UPDRAFT_CASE(TstHomeUpdates, publicWithAnOldToken)
UPDRAFT_CASE(TstHomeUpdates, privateAgainKeepsWhatIsInstalled)
UPDRAFT_CASE(TstHomeUpdates, aFleetsOwnTokenIsNotTouched)
UPDRAFT_CASE(TstHomeUpdates, anotherFleetTakesItsPlace)
UPDRAFT_CASE(TstHomeUpdates, joiningReplacesOnlyTheBuiltInRoot)
