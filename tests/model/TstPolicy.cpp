#include "support/Date.h"
#include "support/DateTime.h"
#include "support/JsonOps.h"
#include "support/Log.h"
#include "support/Rows.h"
#include "support/Test.h"
#include "support/Time.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/Policy.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/model/Rollout.h"

#include <string>
#include <vector>

using namespace updraft;
using Action = Resolution::Action;

// Policy parsing with the Qt types these tests are written in.
static std::optional<Policy> P(const std::string& json, std::string* why = nullptr)
{
    std::string text;
    auto policy = Policy::fromJson(std::string_view(json.c_str(), size_t(json.size())), &text);

    if (why)
    {
        *why = text;
    }

    return policy;
}

static std::string S(const std::string& s)
{
    return s;
}

static base::Version V(const char* v)
{
    return *base::Version::parse(v);
}

static const std::string kPolicy = R"({
  "serial": 42,
  "products": {
    "acme-app": {
      "channels": {
        "stable": {"version": "1.4.2", "rollout_pct": 100, "previous": "1.4.1"},
        "beta":   {"version": "1.5.0-beta.3"},
        "staged": {"version": "1.4.2", "rollout_pct": 0, "previous": "1.4.1"},
        "bad":    {"version": "1.4.0"},
        "staged-noprev": {"version": "1.4.2", "rollout_pct": 0}
      },
      "recalled": ["1.4.0"],
      "pins": {"host-group:lab": "1.3.9", "machine:m-pinned": "1.2.0"},
      "platform_overrides": {"macos-arm64": {"stable": "1.4.1"}}
    }
  }
})";

static Policy policy()
{
    std::string err;
    auto p = P(kPolicy, &err);

    if (!p)
    {
        ::updraft::test::Log::fatal("%s", (err).c_str());
    }

    return *p;
}

static ResolveContext ctx(const std::string& installed = {}, const std::string& channel = "stable",
                          const std::string& platform = "linux-x64", const std::string& machine = "m1",
                          const std::vector<std::string>& groups = {})
{
    ResolveContext context;
    context.product = "acme-app";
    context.channel = S(channel);
    context.platform = S(platform);
    context.machineId = S(machine);

    for (const std::string& g : groups)
    {
        context.hostGroups.push_back(S(g));
    }

    if (!installed.empty())
    {
        context.installed = base::Version::parse(S(installed));
    }

    return context;
}

class TstPolicy
{
public:
    void parse()
    {
        const Policy currentPolicy = policy();

        UPDRAFT_COMPARE(currentPolicy.serial, std::int64_t(42));

        const auto& pp = currentPolicy.products.at("acme-app");

        UPDRAFT_COMPARE(pp.channels.size(), size_t(5));
        REQUIRE(pp.isRecalled(V("1.4.0")));
        UPDRAFT_COMPARE(pp.channels.begin()->second.forceAfterHours, -1); // not set: never forced

        const auto forced =
            P(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"1.0.0","force_after_hours":48}}}}})");

        REQUIRE(forced);
        UPDRAFT_COMPARE(forced->products.at("a").channels.at("s").forceAfterHours, 48);
    }

    void scheduleKeysParseAndTheFormatGateRefusesNewerPolicies()
    {
        const auto p = P(
            R"({"serial":1,"format":2,"products":{"a":{"channels":{"s":{"version":"2.0.0","install_at":"2026-12-20T02:00:00Z","predownload":true,"next":"2.1.0"}},"schedules":{"host-group:lab":{"days":["sat"],"at":"03:00"}}}}})");

        REQUIRE(p);

        const ChannelTarget& target = p->products.at("a").channels.at("s");

        UPDRAFT_COMPARE(*target.installAt, *base::Time::parseIso("2026-12-20T02:00:00Z"));
        REQUIRE(target.predownload);
        UPDRAFT_COMPARE(target.next->toString(), std::string("2.1.0"));
        REQUIRE(p->products.at("a").schedules.at("host-group:lab").slot.enabled);

        // a policy written for a newer agent is refused, not half-understood
        std::string why;

        REQUIRE(!P(R"({"serial":1,"format":3,"products":{}})", &why));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(why, "newer version"), (why).c_str());
        REQUIRE(P(R"({"serial":1,"products":{}})")->format == 1); // no key = format 1
        REQUIRE(!P(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"2.0.0","install_at":"tomorrow"}}}}})"));
        REQUIRE(!P(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"2.0.0","next":"x"}}}}})"));
        REQUIRE(
            !P(R"({"serial":1,"products":{"a":{"schedules":{"lab":{"at":"03:00"}}}}})")); // must be host-group:<name>
        REQUIRE(!P(R"({"serial":1,"products":{"a":{"schedules":{"host-group:lab":{"at":"3am"}}}}})"));
    }

    // one schedule type for the publisher and the admin
    void installScheduleAllowsAndFindsTheNextMoment()
    {
        using updraft::base::TimePoint;

        const auto one = [](const ::updraft::test::DateTime& t)
        {
            return ::updraft::test::DateTime::toStd(t);
        };

        const auto currentOne = [](const ::updraft::base::Json& o)
        {
            return o;
        };

        auto at = [&](int d, int h, int m)
        {
            return one(::updraft::test::DateTime(::updraft::test::Date(2026, 12, d), ::updraft::test::Time(h, m),
                                                 ::updraft::test::DateTime::UTC));
        };

        auto local = [&](int d, int h, int m)
        {
            return one(::updraft::test::DateTime(::updraft::test::Date(2026, 12, d), ::updraft::test::Time(h, m)));
        };

        std::string why;

        // absolute: not before; local time without an offset, a real instant with one
        const auto abs = InstallSchedule::fromJson(
            currentOne(::updraft::test::JsonOps::object({ { "install_at", "2026-12-20T02:00:00Z" } })), &why);

        REQUIRE_MESSAGE(abs, why.c_str());
        REQUIRE(!abs->allows(at(19, 23, 59)));
        REQUIRE(abs->allows(at(20, 2, 0)));
        UPDRAFT_COMPARE(abs->nextAllowed(at(19, 12, 0)), at(20, 2, 0));
        UPDRAFT_COMPARE(abs->nextAllowed(at(21, 12, 0)), at(21, 12, 0));
        UPDRAFT_COMPARE(*InstallSchedule::parseTime("2026-12-20T02:00"),
                        local(20, 2, 0)); // no seconds, no offset: local time
        UPDRAFT_COMPARE(*InstallSchedule::parseTime("2026-12-20 02:00:30+01:00"),
                        at(20, 1, 0) + std::chrono::seconds(30));
        REQUIRE(!InstallSchedule::parseTime("20 December"));

        // weekly slot: Saturday 03:00 for 90 minutes (2026-12-19 is a Saturday)
        const auto slot = InstallSchedule::fromJson(
            currentOne(::updraft::test::JsonOps::object(
            {
                { "days", ::updraft::test::JsonOps::array({ "sat" }) },
                { "at", "03:00" },
                { "duration_minutes", 90 }
            })),
            &why);

        REQUIRE_MESSAGE(slot, why.c_str());
        REQUIRE(slot->slot.enabled);
        REQUIRE(slot->allows(local(19, 3, 30)));
        REQUIRE(!slot->allows(local(19, 4, 30)));
        UPDRAFT_COMPARE(slot->nextAllowed(local(19, 4, 30)), local(26, 3, 0));
        UPDRAFT_COMPARE(slot->nextAllowed(local(14, 9, 0)), local(19, 3, 0));

        // both given: both must hold
        const auto both = InstallSchedule::fromJson(
            currentOne(::updraft::test::JsonOps::object(
            {
                { "install_at", "2026-12-26T00:00" },
                { "days", ::updraft::test::JsonOps::array({ "sat" }) },
                { "at", "03:00" }
            })),
            &why);

        UPDRAFT_COMPARE(both->nextAllowed(local(14, 9, 0)), local(26, 3, 0));
        REQUIRE(!InstallSchedule::fromJson(currentOne(::updraft::test::JsonOps::object()), &why));
        REQUIRE(!InstallSchedule::fromJson(
            currentOne(::updraft::test::JsonOps::object({ { "at", "03:00" }, { "duration_minutes", 0 } })), &why));
        REQUIRE(!InstallSchedule::fromJson(currentOne(::updraft::test::JsonOps::object({ { "install_at", "soon" } })),
                                           &why));
        REQUIRE(!InstallSchedule::fromJson(
            currentOne(::updraft::test::JsonOps::object(
                { { "days", ::updraft::test::JsonOps::array({ "someday" }) }, { "at", "03:00" } })),
            &why));
        REQUIRE_MESSAGE(
            (why.find("schedule") != std::string::npos && why.find("maintenance_window") == std::string::npos),
            why.c_str());
    }

    void parseRefuses_data()
    {
        ::updraft::test::Rows::column("json");
        ::updraft::test::Rows::newRow("no serial") << static_cast<std::string>(std::string(R"({"products":{}})"));
        ::updraft::test::Rows::newRow("bad version") << static_cast<std::string>(
            std::string(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"x"}}}}})"));
        ::updraft::test::Rows::newRow("bad force_after_hours") << static_cast<std::string>(std::string(
            R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"1.0.0","force_after_hours":-5}}}}})"));
        ::updraft::test::Rows::newRow("bad pct") << static_cast<std::string>(
            std::string(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"1.0.0","rollout_pct":101}}}}})"));
    }

    void parseRefuses()
    {
        UPDRAFT_FETCH(std::string, json);
        REQUIRE(!P(json));
    }

    void resolveTable_data()
    {
        ::updraft::test::Rows::column("c");
        ::updraft::test::Rows::column("action");
        ::updraft::test::Rows::column("target");

        ::updraft::test::Rows::newRow("fresh install")
            << static_cast<ResolveContext>(ctx()) << static_cast<int>(int(Action::Install))
            << static_cast<std::string>("1.4.2");
        ::updraft::test::Rows::newRow("upgrade")
            << static_cast<ResolveContext>(ctx("1.3.0")) << static_cast<int>(int(Action::Upgrade))
            << static_cast<std::string>("1.4.2");
        ::updraft::test::Rows::newRow("up to date")
            << static_cast<ResolveContext>(ctx("1.4.2")) << static_cast<int>(int(Action::None))
            << static_cast<std::string>("1.4.2");
        ::updraft::test::Rows::newRow("central recall to older")
            << static_cast<ResolveContext>(ctx("1.5.0")) << static_cast<int>(int(Action::Downgrade))
            << static_cast<std::string>("1.4.2");
        ::updraft::test::Rows::newRow("beta channel")
            << static_cast<ResolveContext>(ctx("1.4.2", "beta")) << static_cast<int>(int(Action::Upgrade))
            << static_cast<std::string>("1.5.0-beta.3");
        ::updraft::test::Rows::newRow("platform override")
            << static_cast<ResolveContext>(ctx("1.4.2", "stable", "macos-arm64"))
            << static_cast<int>(int(Action::Downgrade)) << static_cast<std::string>("1.4.1");
        ::updraft::test::Rows::newRow("group pin beats channel")
            << static_cast<ResolveContext>(ctx("1.4.2", "stable", "linux-x64", "m1", { "lab" }))
            << static_cast<int>(int(Action::Downgrade)) << static_cast<std::string>("1.3.9");
        ::updraft::test::Rows::newRow("machine pin beats group")
            << static_cast<ResolveContext>(ctx("1.4.2", "stable", "linux-x64", "m-pinned", { "lab" }))
            << static_cast<int>(int(Action::Downgrade)) << static_cast<std::string>("1.2.0");
        ::updraft::test::Rows::newRow("outside rollout stays")
            << static_cast<ResolveContext>(ctx("1.4.1", "staged")) << static_cast<int>(int(Action::None))
            << static_cast<std::string>("");
        ::updraft::test::Rows::newRow("outside rollout fresh -> previous")
            << static_cast<ResolveContext>(ctx({}, "staged")) << static_cast<int>(int(Action::Install))
            << static_cast<std::string>("1.4.1");
        ::updraft::test::Rows::newRow("running recalled, outside rollout -> previous")
            << static_cast<ResolveContext>(ctx("1.4.0", "staged")) << static_cast<int>(int(Action::Upgrade))
            << static_cast<std::string>("1.4.1");
        ::updraft::test::Rows::newRow("recalled, outside rollout, no previous -> channel")
            << static_cast<ResolveContext>(ctx("1.4.0", "staged-noprev")) << static_cast<int>(int(Action::Upgrade))
            << static_cast<std::string>("1.4.2");
        ::updraft::test::Rows::newRow("behind previous, outside rollout -> previous")
            << static_cast<ResolveContext>(ctx("1.0.0", "staged")) << static_cast<int>(int(Action::Upgrade))
            << static_cast<std::string>("1.4.1");
        ::updraft::test::Rows::newRow("recall matches despite build metadata")
            << static_cast<ResolveContext>(ctx("1.4.0+ci.7", "staged")) << static_cast<int>(int(Action::Upgrade))
            << static_cast<std::string>("1.4.1");
        ::updraft::test::Rows::newRow("channel targets recalled, no previous")
            << static_cast<ResolveContext>(ctx("1.3.0", "bad")) << static_cast<int>(int(Action::Blocked))
            << static_cast<std::string>("");
        ::updraft::test::Rows::newRow("unknown channel")
            << static_cast<ResolveContext>(ctx("1.3.0", "nope")) << static_cast<int>(int(Action::None))
            << static_cast<std::string>("");
    }

    void resolveTable()
    {
        UPDRAFT_FETCH(ResolveContext, c);
        UPDRAFT_FETCH(int, action);
        UPDRAFT_FETCH(std::string, target);

        const Resolution resolution = policy().resolve(c);

        REQUIRE_MESSAGE(
            int(resolution.action) == action,
            (::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("action %1, reason: %2"),
                                                                       std::to_string(int(resolution.action))),
                                          resolution.reason))
                .c_str());
        UPDRAFT_COMPARE(resolution.target ? resolution.target->toString() : std::string(), target);
    }

    void rolloutBucketIsStableAndSpread()
    {
        UPDRAFT_COMPARE(Rollout::bucket("m1", "app", "1.0.0"), Rollout::bucket("m1", "app", "1.0.0"));

        // Fixed value (SHA-256 of "machine-a:acme-app:1.4.2", first 4 bytes BE, mod 100) guards
        // against algorithm changes that would reshuffle every fleet, and proves cross-OS determinism.
        UPDRAFT_COMPARE(Rollout::bucket("machine-a", "acme-app", "1.4.2"), 83);

        int counts[10] = {};

        for (int i = 0; i < 5000; ++i)
        {
            const int bucket = Rollout::bucket(std::to_string(i), "app", "1.0.0");

            REQUIRE((bucket >= 0 && bucket < 100));
            ++counts[bucket / 10];
        }

        for (int c : counts)
        {
            REQUIRE_MESSAGE((c > 400 && c < 600), "bucket distribution is badly skewed");
        }
    }

    void stagedRolloutRespectsBucket()
    {
        // 30% rollout: exactly the machines with bucket < 30 get the new version.
        const std::string json = R"({"serial":1,"products":{"p":{"channels":{"stable":
            {"version":"2.0.0","rollout_pct":30,"previous":"1.0.0"}}}}})";
        const Policy policy = *P(json);
        int upgraded = 0;

        for (int i = 0; i < 1000; ++i)
        {
            ResolveContext context;
            context.product = "p";
            context.machineId = std::to_string(i);
            context.installed = V("1.0.0");
            const auto resolved = policy.resolve(context);
            const bool inBucket = Rollout::bucket(context.machineId, "p", "2.0.0") < 30;

            UPDRAFT_COMPARE(resolved.action == Action::Upgrade, inBucket);
            upgraded += inBucket;
        }

        REQUIRE((upgraded > 230 && upgraded < 370));
    }

    void loweredChannelRecallsWholeFleet()
    {
        // Recall by lowering the channel while a partial rollout_pct is still set:
        // every machine above the channel version must come down, regardless of bucket.
        const std::string json = R"({"serial":2,"products":{"p":{"channels":{"stable":
            {"version":"1.4.2","rollout_pct":25,"previous":"1.4.1"}}}}})";
        const Policy policy = *P(json);
        for (int i = 0; i < 1000; ++i)
        {
            ResolveContext context;
            context.product = "p";
            context.machineId = std::to_string(i);
            context.installed = V("1.5.0");
            const auto resolved = policy.resolve(context);

            UPDRAFT_COMPARE(int(resolved.action), int(Action::Downgrade));
            UPDRAFT_COMPARE(resolved.target->toString(), std::string("1.4.2"));
        }
    }

    // Package products keep the distro's version strings raw; anything a semver channel has beyond one version is
    // refused.
    void packageProductsKeepRawVersions()
    {
        std::string why;
        const auto p = P(
            R"({"serial":3,"packages":{"vm-tools":{"channels":{"stable":"latest","lts":"2:12.5.0-1~deb13u1"},)"
            R"("pins":{"machine:m1":"2:12.4.0-1","host-group:lab":"12.3.0-2"},"platform_overrides":{"linux-arm64":{"stable":"2:12.5.0-1"}}}}})",
            &why);

        REQUIRE_MESSAGE(p, why);

        ResolveContext ctx;
        ctx.product = "vm-tools";
        ctx.platform = "linux-x64";

        UPDRAFT_COMPARE(p->packageTarget(ctx).version, std::string("latest"));
        ctx.channel = "lts";
        UPDRAFT_COMPARE(p->packageTarget(ctx).version, std::string("2:12.5.0-1~deb13u1"));
        ctx.channel = "stable";
        ctx.platform = "linux-arm64";
        UPDRAFT_COMPARE(p->packageTarget(ctx).version, std::string("2:12.5.0-1"));
        ctx.hostGroups = { "lab" };
        UPDRAFT_COMPARE(p->packageTarget(ctx).version, std::string("12.3.0-2"));
        ctx.machineId = "m1";
        UPDRAFT_COMPARE(p->packageTarget(ctx).version, std::string("2:12.4.0-1"));
        UPDRAFT_COMPARE(p->packageTarget(ctx).reason, std::string("pinned (machine)"));
        ctx.channel = "nightly";
        ctx.machineId.clear();
        ctx.hostGroups.clear();
        UPDRAFT_COMPARE(p->packageTarget(ctx).version, std::string());
        ctx.product = "other";
        UPDRAFT_COMPARE(p->packageTarget(ctx).reason, std::string("product not in policy"));
        REQUIRE(p->products.empty());

        const std::vector<std::pair<std::string, std::string>> bad =
        {
            {
                R"({"stable":{"version":"1.0"}})",
                "a package channel names one version string"
            },
            {
                R"({"stable":"1.0; reboot"})",
                "a package channel names one version string"
            },
            {
                R"({"stable":"-1"})",
                "a package channel names one version string"
            },
            {
                R"({"stable":""})",
                "a package channel names one version string"
            },
        };

        for (const auto& [channels, expect] : bad)
        {
            REQUIRE_MESSAGE(!P(R"({"serial":3,"packages":{"t":{"channels":)" + channels + "}}}", &why), channels);
            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, why);
        }

        REQUIRE(!P(R"({"serial":3,"packages":{"t":{"channels":{"stable":"1"},"recalled":["1"]}}})", &why));
        REQUIRE_MESSAGE(why.find("'recalled' is not read for a package product") != std::string::npos, why);
        REQUIRE(!P(R"({"serial":3,"packages":{"t":{"pins":{"machine:m":"latest"}}}})", &why));
        REQUIRE_MESSAGE(why.find("invalid pin") != std::string::npos, why);
        REQUIRE(!P(R"({"serial":3,"packages":{"t":{"pins":{"m":"1"}}}})", &why));
        REQUIRE(!P(R"({"serial":3,"packages":[]})", &why));
        REQUIRE(!P(
            R"({"serial":3,"products":{"t":{"channels":{"stable":{"version":"1.0.0"}}}},"packages":{"t":{"channels":{"stable":"1"}}}})",
            &why));
        REQUIRE_MESSAGE(why.find("both a product and a package product") != std::string::npos, why);
    }

    // The channel's date counts for its own version only, a group's schedule for everything.
    void whatHoldsATargetBack()
    {
        const auto p = P(
            R"({"serial":1,"format":2,"products":{"app":{"channels":{"stable":{"version":"2.0.0","install_at":"2026-12-20T02:00:00Z","force_after_hours":48}},
            "schedules":{"host-group:lab":{"install_at":"2026-12-22T02:00:00Z"}},"pins":{"machine:m2":"1.0.0"}}}})");

        REQUIRE(p);

        const base::TimePoint day = *base::Time::parseIso("2026-12-19T02:00:00Z");

        const auto wait = [&](const std::string& machine, std::vector<std::string> groups, PolicyTarget* t)
        {
            const ResolveContext ctx
            {
                "app",
                "stable",
                "windows-x64",
                machine,
                std::move(groups),
                {}
            };

            *t = PolicyTarget::of(*p, ctx, p->resolve(ctx));

            return t->waitsUntil(day);
        };

        PolicyTarget target;

        REQUIRE(wait("m1", {}, &target) == day + std::chrono::hours(24));
        REQUIRE((target.forceAfterHours == 48 && target.floor == day + std::chrono::hours(24)));
        REQUIRE(!target.waitsUntil(day + std::chrono::hours(24)));
        REQUIRE(wait("m1", { "lab" }, &target) == day + std::chrono::hours(72));
        REQUIRE(!wait("m2", {}, &target));
        REQUIRE((target.forceAfterHours == -1 && !target.floor));
    }
};

UPDRAFT_CASE(TstPolicy, parse)
UPDRAFT_CASE(TstPolicy, scheduleKeysParseAndTheFormatGateRefusesNewerPolicies)
UPDRAFT_CASE(TstPolicy, installScheduleAllowsAndFindsTheNextMoment)
UPDRAFT_DATA_CASE(TstPolicy, parseRefuses)
UPDRAFT_DATA_CASE(TstPolicy, resolveTable)
UPDRAFT_CASE(TstPolicy, rolloutBucketIsStableAndSpread)
UPDRAFT_CASE(TstPolicy, stagedRolloutRespectsBucket)
UPDRAFT_CASE(TstPolicy, loweredChannelRecallsWholeFleet)
UPDRAFT_CASE(TstPolicy, packageProductsKeepRawVersions)
UPDRAFT_CASE(TstPolicy, whatHoldsATargetBack)
