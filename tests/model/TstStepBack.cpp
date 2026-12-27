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
            Policy p;
            p.stepBacks = words;
            Resolution r;
            r.action = Action::Downgrade;
            r.target = Version::parse("1.0.0");
            const Trust t = trust();
            return GoingBack(t, p, signer, machine, at == base::TimePoint{} ? now : at)
                .check(r, ResolveContext{ "app" }, Version::parse(had));
        }
    };

public:
    void onlyAPersonsWordCounts()
    {
        Fleet f;
        const Resolution no = f.ask({});
        REQUIRE((no.action == Action::Blocked && no.needsPerson));
        REQUIRE(base::Text::contains(no.reason, "from 2.0.0 to 1.0.0"));
        REQUIRE(f.ask({ f.word(f.pat) }).action == Action::Downgrade);
        REQUIRE(f.ask({}, "2.0.0", "pat").action == Action::Downgrade); // the policy itself is a person's

        for (const std::string& who : { std::string("nobody"), std::string() })
        {
            REQUIRE(f.ask({}, "2.0.0", who).needsPerson);
        }

        REQUIRE(f.ask({ f.word(f.server) }).needsPerson);
        REQUIRE(f.ask({ f.word(f.tim) }).needsPerson); // a person without the right
        REQUIRE(f.ask({ f.word(base::Crypto::generateKeyPair().secretKey) }).needsPerson);
        CarriedStepBack turned = f.word(f.pat, "1.5.0");
        turned.document = base::Text::replaceAll(turned.document, "1.5.0", "2.0.0");
        REQUIRE(f.ask({ turned }).needsPerson);
        const Trust t = f.trust();
        const auto w = f.word(f.pat);
        const auto s = f.word(f.server);
        REQUIRE(t.vouched(DocumentKind::StepBack, Right::kPolicy, w.document, w.signatures, f.now).empty());
        REQUIRE(!t.vouched(DocumentKind::StepBack, Right::kPolicy, s.document, s.signatures, f.now).empty());
    }

    void itCountsForWhatItNames()
    {
        Fleet f;
        REQUIRE(f.ask({ f.word(f.pat, "2.0.0", "1.0.0", "other") }).needsPerson);
        REQUIRE(f.ask({ f.word(f.pat, "2.0.0", "0.9.0") }).needsPerson); // to that one exactly
        REQUIRE(f.ask({ f.word(f.pat) }, "2.1.0").needsPerson);          // newer than it says
        REQUIRE(f.ask({ f.word(f.pat) }, "1.5.0").action == Action::Downgrade);
        REQUIRE(f.ask({ f.word(f.pat) }, "2.0.0+5").action == Action::Downgrade); // the same version, built again
        REQUIRE(f.ask({ f.word(f.pat, "2.1.0"), f.word(f.server), f.word(f.pat, "1.1.0") }).action ==
                Action::Downgrade);
        const auto short_ = f.word(f.pat, "2.0.0", "1.0.0", "app", 1);
        REQUIRE(f.ask({ short_ }, "2.0.0", "server", f.now + std::chrono::hours(23)).action == Action::Downgrade);
        REQUIRE(f.ask({ short_ }, "2.0.0", "server", f.now + kDay).needsPerson);
        f.account("pat").allMachines = false;
        f.account("pat").machines = { std::string(32, 'b') };
        REQUIRE(f.ask({ f.word(f.pat) }).needsPerson); // not a machine of theirs
    }

    void whatIsNotGoingBackIsLeftAlone()
    {
        Fleet f;
        REQUIRE(f.ask({}, "1.0.0").action == Action::Downgrade); // the same version: as the policy decided
        REQUIRE(f.ask({}, "0.9.0").action == Action::Downgrade);
        const Trust t = f.trust();
        const Policy p;
        const GoingBack g(t, p, "server", f.machine, f.now);
        Resolution r;
        r.action = Action::Install;
        r.target = Version::parse("1.0.0");
        REQUIRE(g.check(r, ResolveContext{ "app" }, std::nullopt).action == Action::Install); // it never had one
        REQUIRE(
            g.check(r, ResolveContext{ "app" }, Version::parse("2.0.0")).needsPerson); // removed and installed again
        const auto unknown = [](const std::string&, const std::string&)
        {
            return std::optional<bool>();
        };

        REQUIRE(!g.allowed(ResolveContext{ "app" }, "2.0.0", "1.0.0", unknown));
    }

    // A person pinned the group "old", and the fleet server says that this machine is in it.
    void aGroupFromTheServerIsNoWord()
    {
        Fleet f;
        std::string why;
        const auto p = Policy::fromJson(
            R"({"serial":1,"products":{"app":{"channels":{"stable":{"version":"2.0.0"}},"pins":{"host-group:old":"1.0.0","host-group:new":"2.0.0"}}},)"
            R"("packages":{"tool":{"channels":{"stable":"2.0-1"},"pins":{"host-group:old":"1.0-1"}}}})",
            &why);
        REQUIRE_MESSAGE(p, why);
        const Trust t = f.trust();
        const GoingBack g(t, *p, "pat", f.machine, f.now);
        const auto ask = [&](std::vector<std::string> groups, std::optional<std::vector<std::string>> own)
        {
            ResolveContext ctx{ "app" };
            ctx.hostGroups = std::move(groups);
            ctx.ownGroups = std::move(own);
            ctx.installed = Version::parse("2.0.0");
            return g.check(p->resolve(ctx), ctx, ctx.installed);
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
        REQUIRE(!g.allowed(tool, "2.0-1", "1.0-1", {}));
        tool.ownGroups = tool.hostGroups;
        REQUIRE(g.allowed(tool, "2.0-1", "1.0-1", {}));
        REQUIRE((ResolveContext::groupsIn(R"({"host_groups":["a","b"]})") == std::vector<std::string>{ "a", "b" } &&
                 ResolveContext::groupsIn("{").empty()));
    }

    // Once the server's account is gone, its serials bar nothing any more, but what a person signed before them is old
    // all the same.
    void anOldPolicyIsNobodysWord()
    {
        AcceptedSerials s{ std::string(Right::kPolicy) };
        UPDRAFT_COMPARE(s.newestBy(), std::string());
        s.accept("pat", 5, std::string(64, 'a'));
        UPDRAFT_COMPARE(s.newestBy(), std::string("pat"));
        REQUIRE((s.isLast(std::string(64, 'a')) && !s.isLast(std::string(64, 'b'))));
        s.accept("server", 10, std::string(64, 'b'));
        UPDRAFT_COMPARE(s.newestBy(), std::string("server"));
        s.accept("pat", 5, std::string(64, 'a')); // brought out again
        UPDRAFT_COMPARE(s.newestBy(), std::string());
        s.accept("pat", 10, std::string(64, 'c')); // another one with that number
        UPDRAFT_COMPARE(s.newestBy(), std::string());
        s.accept("pat", 10, std::string(64, 'b')); // the same one, signed by a person, too
        UPDRAFT_COMPARE(s.newestBy(), std::string("pat"));
        s.accept("pat", 11, std::string(64, 'd'));
        UPDRAFT_COMPARE(s.newestBy(), std::string("pat"));
    }

    void damagedOnesAreRefused()
    {
        Fleet f;
        const std::string good = f.word(f.pat).document;
        REQUIRE(StepBack::parse(good, nullptr)->dump() == good);
        const auto refused = [&](const char* key, Json value)
        {
            Json o = *Json::parse(good);
            o.set(key, std::move(value));
            std::string why;
            const bool no = !StepBack::parse(o.dump(), &why);
            REQUIRE_MESSAGE((no && !why.empty()), key);
            Policy p;
            const Json list =
                Json(Json::Array{ Json().set("document", o.dump()).set("signatures", f.word(f.pat).signatures) });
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
        refused("until", Time::toIso(f.now));
        refused("until", Time::toIso(f.now + 91 * kDay));
        refused("until", "soon");
        refused("more", true);

        for (const char* text : { "", "[]", "null", "{}" })
        {
            REQUIRE(!StepBack::parse(text, nullptr));
        }

        std::string why;
        REQUIRE(!StepBack::sign({ "app", "2.0.0", "2.0.0", f.now, f.now + kDay }, f.pat, &why));
        REQUIRE(!StepBack::sign({ "app", "2.0.0", "1.0.0", f.now, f.now + kDay }, "short", &why));
        const auto w = f.word(f.pat);
        const auto many = [&](std::size_t n)
        {
            Json all = Json::Array();

            for (std::size_t i = 0; i < n; ++i)
            {
                all.push(Json().set("document", w.document).set("signatures", w.signatures));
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
