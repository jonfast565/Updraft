// Mutation fuzzing of what the build pool reads: its settings, its record and GitHub's answers. Fixed seeds; nothing
// may crash, hang or half-accept, and no spoilt answer may pass for "the runner is gone".
#include "FuzzSupport.h"
#include "GitHubOrg.h"
#include "support/Random.h"
#include "support/Test.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/build_pool/GitHubRunners.h"
#include "updraft/build_pool/PoolRecord.h"

using namespace updraft;
using namespace updraft::build_pool;

class TstFuzzBuildPool
{
public:
    void settings()
    {
        test::Random rng(0x3A71);
        const std::string seed = "{\"linux\":" + std::string(kPool) + "}";
        std::string why;

        REQUIRE(PoolSettings::readAll(*base::Json::parse(seed), &why));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto json = base::Json::parse(mutate(rng, seed));

            if (!json)
            {
                continue;
            }

            why.clear();

            const auto pools = PoolSettings::readAll(*json, &why);

            REQUIRE((pools || !why.empty()));

            for (const auto& [name, p] : pools.value_or(std::map<std::string, PoolSettings>{}))
            {
                REQUIRE((PoolSettings::validName(name) && PoolSettings::validOrganization(p.organization)));
                REQUIRE((p.waiting <= p.atOnce && p.atOnce <= PoolSettings::kMaxAtOnce && !p.labels.empty()));
                REQUIRE(PoolSettings::read(p.toJson(), &why) == p);
            }
        }
    }

    void records()
    {
        test::Random rng(0x3A72);
        const std::string seed =
            R"({"vms":[{"pool":"linux","name":"build-linux-0123456789ab","id":"105/u","stage":"waiting","since":"2027-01-02T08:00:00.000Z",
            "runner":21,"joined":true,"handed":true,"runner_off":false,"vm_off":false,"force":false,"with":)" +
            std::string(kPool) + R"(}],"pools":{"linux":{"paused":false,"stopped":"","failed_in_row":1,"done":5}}})";

        REQUIRE(PoolRecord::fromJson(seed));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto record = PoolRecord::fromJson(mutate(rng, seed));

            for (const BuildVm& vm : record ? record->vms : std::vector<BuildVm>{})
            {
                REQUIRE((BuildVm::isName(vm.name) && vm.name.starts_with("build-" + vm.pool + "-")));
            }

            if (record)
            {
                REQUIRE(PoolRecord::fromJson(record->toJson()));
            }
        }
    }

    void answers()
    {
        test::Random rng(0x3A73);
        const std::string name = "build-linux-0123456789ab";
        const std::string seed = R"({"total_count":1,"runners":[{"id":21,"name":")" + name +
                                 R"(","status":"online","busy":true,"version":"2.330.0"}]})";
        std::string answer;

        const auto send = [&](const std::string&, const std::string& path, const std::string&, const std::string&)
        {
            return GitHubRunners::Answer
            {
                200,
                path.ends_with("/installation") ? R"({"id":5})"
                : path.ends_with("/access_tokens")
                    ? R"({"token":"t","expires_at":"2027-01-02T08:00:00Z"})"
                    : answer,
                {}
            };
        };

        const auto now = []
        {
            return base::TimePoint{};
        };

        GitHubRunners client({ "Iv1", GitHubOrg::newKey(2048) }, send, now);

        answer = seed;
        REQUIRE((client.state(name, 21, "my-org") == RunnerSource::State::Busy));

        int gone = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            answer = mutate(rng, seed);
            client.forgetLooks();

            const bool isGone = client.state(name, 21, "my-org") == RunnerSource::State::Gone;
            const auto json = base::Json::parse(answer);

            gone += isGone ? 1 : 0;
            REQUIRE_MESSAGE((!isGone || (json && (*json)["runners"].isArray() &&
                                         !base::Text::contains(answer, "\"name\":\"" + name + "\""))),
                            answer);
            (void)client.remove(name, 0, "my-org");
            (void)client.join(name, PoolSettings());
        }

        REQUIRE(gone > 0); // another name in its place
    }

private:
    static constexpr const char* kPool =
        R"({"hypervisor":"proxmox","template":"build-debian","network":"builds","waiting":1,"at_once":3,"cpus":4,"memory_mib":8192,"max_minutes":120,"github":{"organization":"my-org","runner_group":"basement","labels":["basement-linux"]}})";
};

UPDRAFT_CASE(TstFuzzBuildPool, settings)
UPDRAFT_CASE(TstFuzzBuildPool, records)
UPDRAFT_CASE(TstFuzzBuildPool, answers)
