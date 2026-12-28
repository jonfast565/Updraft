// When a machine may go back to an older version: the one rule of the agent and of the clients for old systems.
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/model/AcceptedSerials.h"
#include "updraft/model/GoingBack.h"
#include "updraft/model/StepBack.h"

using namespace updraft;
using base::Json;
using base::Time;
using base::Version;
using test::TestFleet;

class TstStepBack
{
    using Action = Resolution::Action;
    static constexpr std::chrono::hours kDay{ 24 };

    struct Fleet : TestFleet
    {
        std::string pat = person("pat", { "policy" });
        std::string server = service("server", { "policy", "settings" });
        std::string tim = person("tim", { "release" });
        base::TimePoint now = std::chrono::floor<std::chrono::seconds>(Time::now());
        const std::string machine = std::string(32, 'a');

        CarriedStepBack word(const std::string& key, const std::string& from = "2.0.0", const std::string& to = "1.0.0",
                             const std::string& product = "app", int days = 10) const
        {
            std::string why;
            const auto made = StepBack::sign({ product, from, to, now, now + days * kDay }, key, &why);

            REQUIRE_MESSAGE(made, why);
            return *made;
        }

        // What a policy of the server that asks for 1.0.0 comes to on a machine that had `had`.
        Resolution ask(const std::vector<CarriedStepBack>& words, const std::string& had = "2.0.0",
                       const std::string& signer = "server", base::TimePoint at = {}) const
        {
            Policy policy;
            policy.stepBacks = words;
            Resolution resolution;
            resolution.action = Action::Downgrade;
            resolution.target = Version::parse("1.0.0");
            const Trust currentTrust = trust();

            return GoingBack(currentTrust, policy, signer, machine, at == base::TimePoint{} ? now : at)
                .check(resolution, ResolveContext{ "app" }, Version::parse(had));
        }
    };

public:
    void onlyAPersonsWordCounts()
    {
        Fleet fleet;
        const Resolution no = fleet.ask({});

        REQUIRE((no.action == Action::Blocked && no.needsPerson));
        REQUIRE(base::Text::contains(no.reason, "from 2.0.0 to 1.0.0"));
        REQUIRE(fleet.ask({ fleet.word(fleet.pat) }).action == Action::Downgrade);
        REQUIRE(fleet.ask({}, "2.0.0", "pat").action == Action::Downgrade); // the policy itself is a person's

        for (const std::string& who : { std::string("nobody"), std::string() })
        {
            REQUIRE(fleet.ask({}, "2.0.0", who).needsPerson);
        }

        REQUIRE(fleet.ask({ fleet.word(fleet.server) }).needsPerson);
        REQUIRE(fleet.ask({ fleet.word(fleet.tim) }).needsPerson); // a person without the right
        REQUIRE(fleet.ask({ fleet.word(base::Crypto::generateKeyPair().secretKey) }).needsPerson);

        CarriedStepBack turned = fleet.word(fleet.pat, "1.5.0");
        turned.document = base::Text::replaceAll(turned.document, "1.5.0", "2.0.0");

        REQUIRE(fleet.ask({ turned }).needsPerson);

        const Trust trust = fleet.trust();
        const auto word = fleet.word(fleet.pat);
        const auto otherWord = fleet.word(fleet.server);

        REQUIRE(
            trust.vouched(DocumentKind::StepBack, Right::kPolicy, word.document, word.signatures, fleet.now).empty());
        REQUIRE(
            !trust.vouched(DocumentKind::StepBack, Right::kPolicy, otherWord.document, otherWord.signatures, fleet.now)
                 .empty());
    }

    void itCountsForWhatItNames()
    {
        Fleet fleet;

        REQUIRE(fleet.ask({ fleet.word(fleet.pat, "2.0.0", "1.0.0", "other") }).needsPerson);
        REQUIRE(fleet.ask({ fleet.word(fleet.pat, "2.0.0", "0.9.0") }).needsPerson); // to that one exactly
        REQUIRE(fleet.ask({ fleet.word(fleet.pat) }, "2.1.0").needsPerson);          // newer than it says
        REQUIRE(fleet.ask({ fleet.word(fleet.pat) }, "1.5.0").action == Action::Downgrade);
        REQUIRE(fleet.ask({ fleet.word(fleet.pat) }, "2.0.0+5").action ==
                Action::Downgrade); // the same version, built again
        REQUIRE(fleet.ask({ fleet.word(fleet.pat, "2.1.0"), fleet.word(fleet.server), fleet.word(fleet.pat, "1.1.0") })
                    .action == Action::Downgrade);

        const auto short_ = fleet.word(fleet.pat, "2.0.0", "1.0.0", "app", 1);

        REQUIRE(fleet.ask({ short_ }, "2.0.0", "server", fleet.now + std::chrono::hours(23)).action ==
                Action::Downgrade);
        REQUIRE(fleet.ask({ short_ }, "2.0.0", "server", fleet.now + kDay).needsPerson);
        fleet.account("pat").allMachines = false;
        fleet.account("pat").machines = { std::string(32, 'b') };
        REQUIRE(fleet.ask({ fleet.word(fleet.pat) }).needsPerson); // not a machine of theirs
    }

    void whatIsNotGoingBackIsLeftAlone()
    {
        Fleet fleet;

        REQUIRE(fleet.ask({}, "1.0.0").action == Action::Downgrade); // the same version: as the policy decided
        REQUIRE(fleet.ask({}, "0.9.0").action == Action::Downgrade);

        const Trust trust = fleet.trust();
        const Policy policy;
        const GoingBack back(trust, policy, "server", fleet.machine, fleet.now);
        Resolution resolution;
        resolution.action = Action::Install;
        resolution.target = Version::parse("1.0.0");

        REQUIRE(back.check(resolution, ResolveContext{ "app" }, std::nullopt).action ==
                Action::Install); // it never had one
        REQUIRE(back.check(resolution, ResolveContext{ "app" }, Version::parse("2.0.0"))
                    .needsPerson); // removed and installed again

        const auto unknown = [](const std::string&, const std::string&)
        {
            return std::optional<bool>();
        };

        REQUIRE(!back.allowed(ResolveContext{ "app" }, "2.0.0", "1.0.0", unknown));
    }

    // A person pinned the group "old", and the fleet server says that this machine is in it.
    void aGroupFromTheServerIsNoWord()
    {
        Fleet fleet;
        std::string why;
        const auto policy = Policy::fromJson(
            R"({"serial":1,"products":{"app":{"channels":{"stable":{"version":"2.0.0"}},"pins":{"host-group:old":"1.0.0","host-group:new":"2.0.0"}}},)"
            R"("packages":{"tool":{"channels":{"stable":"2.0-1"},"pins":{"host-group:old":"1.0-1"}}}})",
            &why);

        REQUIRE_MESSAGE(policy, why);

        const Trust trust = fleet.trust();
        const GoingBack back(trust, *policy, "pat", fleet.machine, fleet.now);

        const auto ask = [&](std::vector<std::string> groups, std::optional<std::vector<std::string>> own)
        {
            ResolveContext ctx{ "app" };
            ctx.hostGroups = std::move(groups);
            ctx.ownGroups = std::move(own);
            ctx.installed = Version::parse("2.0.0");

            return back.check(policy->resolve(ctx), ctx, ctx.installed);
        };

        REQUIRE(ask({ "old" }, std::nullopt).action == Action::Downgrade);
        REQUIRE(ask({ "old" }, std::vector<std::string>{ "old" }).action == Action::Downgrade);
        REQUIRE(ask({ "old" }, std::vector<std::string>{}).needsPerson);
        REQUIRE(ask({ "old" }, std::vector<std::string>{ "new" }).needsPerson);
        REQUIRE(ask({ "old", "more" }, std::vector<std::string>{ "old" }).action ==
                Action::Downgrade); // it would go there anyway

        ResolveContext tool{ "tool" };
        tool.hostGroups = { "old" };
        tool.ownGroups = std::vector<std::string>{};

        REQUIRE(!back.allowed(tool, "2.0-1", "1.0-1", {}));
        tool.ownGroups = tool.hostGroups;
        REQUIRE(back.allowed(tool, "2.0-1", "1.0-1", {}));
        REQUIRE((ResolveContext::groupsIn(R"({"host_groups":["a","b"]})") == std::vector<std::string>{ "a", "b" } &&
                 ResolveContext::groupsIn("{").empty()));
    }

    // Once the server's account is gone, its serials bar nothing any more, but what a person signed before them is old
    // all the same.
    void anOldPolicyIsNobodysWord()
    {
        AcceptedSerials serials{ std::string(Right::kPolicy) };

        UPDRAFT_COMPARE(serials.newestBy(), std::string());
        serials.accept("pat", 5, std::string(64, 'a'));
        UPDRAFT_COMPARE(serials.newestBy(), std::string("pat"));
        REQUIRE((serials.isLast(std::string(64, 'a')) && !serials.isLast(std::string(64, 'b'))));
        serials.accept("server", 10, std::string(64, 'b'));
        UPDRAFT_COMPARE(serials.newestBy(), std::string("server"));
        serials.accept("pat", 5, std::string(64, 'a')); // brought out again
        UPDRAFT_COMPARE(serials.newestBy(), std::string());
        serials.accept("pat", 10, std::string(64, 'c')); // another one with that number
        UPDRAFT_COMPARE(serials.newestBy(), std::string());
        serials.accept("pat", 10, std::string(64, 'b')); // the same one, signed by a person, too
        UPDRAFT_COMPARE(serials.newestBy(), std::string("pat"));
        serials.accept("pat", 11, std::string(64, 'd'));
        UPDRAFT_COMPARE(serials.newestBy(), std::string("pat"));
    }

    void damagedOnesAreRefused()
    {
        Fleet fleet;
        const std::string good = fleet.word(fleet.pat).document;

        REQUIRE(StepBack::parse(good, nullptr)->dump() == good);

        const auto refused = [&](const char* key, Json value)
        {
            Json parsed = *Json::parse(good);

            parsed.set(key, std::move(value));

            std::string why;
            const bool no = !StepBack::parse(parsed.dump(), &why);

            REQUIRE_MESSAGE((no && !why.empty()), key);

            Policy policy;
            const Json list = Json(Json::Array
            {
                Json().set("document", parsed.dump()).set("signatures", fleet.word(fleet.pat).signatures)
            });

            REQUIRE_MESSAGE(
                !Policy::fromJson(
                    Json().set("serial", 1).set("products", Json(Json::Object{})).set("step_backs", list).dump(), &why),
                key);
        };

        refused("format", 2);
        refused("product", "");
        refused("from", "1.0.0");
        refused("to", "latest");
        refused("to", "--root=/");
        refused("until", Time::toIso(fleet.now));
        refused("until", Time::toIso(fleet.now + 91 * kDay));
        refused("until", "soon");
        refused("more", true);

        for (const char* text : { "", "[]", "null", "{}" })
        {
            REQUIRE(!StepBack::parse(text, nullptr));
        }

        std::string why;

        REQUIRE(!StepBack::sign({ "app", "2.0.0", "2.0.0", fleet.now, fleet.now + kDay }, fleet.pat, &why));
        REQUIRE(!StepBack::sign({ "app", "2.0.0", "1.0.0", fleet.now, fleet.now + kDay }, "short", &why));

        const auto word = fleet.word(fleet.pat);

        const auto many = [&](std::size_t n)
        {
            Json all = Json::Array();

            for (std::size_t i = 0; i < n; ++i)
            {
                all.push(Json().set("document", word.document).set("signatures", word.signatures));
            }

            return Policy::fromJson(
                Json().set("serial", 1).set("products", Json(Json::Object{})).set("step_backs", std::move(all)).dump());
        };

        REQUIRE((many(Policy::kMaxStepBacks) && !many(Policy::kMaxStepBacks + 1)));
    }
};

UPDRAFT_CASE(TstStepBack, onlyAPersonsWordCounts)
UPDRAFT_CASE(TstStepBack, itCountsForWhatItNames)
UPDRAFT_CASE(TstStepBack, whatIsNotGoingBackIsLeftAlone)
UPDRAFT_CASE(TstStepBack, aGroupFromTheServerIsNoWord)
UPDRAFT_CASE(TstStepBack, anOldPolicyIsNobodysWord)
UPDRAFT_CASE(TstStepBack, damagedOnesAreRefused)
