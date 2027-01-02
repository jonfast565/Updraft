#include "updraft/build_pool/BuildVm.h"

#include "updraft/base/Crypto.h"
#include "updraft/build_pool/PoolSettings.h"

#include <algorithm>
#include <array>
#include <utility>

namespace updraft::build_pool
{

namespace
{

constexpr std::string_view kStart = "build-";
constexpr std::size_t kMark = 12;

constexpr std::array<std::pair<BuildVm::Stage, std::string_view>, 7> kStages
{
    {
        { BuildVm::Stage::Making, "making" },
        { BuildVm::Stage::Starting, "starting" },
        { BuildVm::Stage::Joining, "joining" },
        { BuildVm::Stage::Waiting, "waiting" },
        { BuildVm::Stage::Working, "working" },
        { BuildVm::Stage::Ending, "ending" },
        { BuildVm::Stage::Leaving, "leaving" }
    }
};

} // namespace

std::string BuildVm::newName(const std::string& pool)
{
    return std::string(kStart) + pool + "-" + base::Crypto::toHex(base::Crypto::randomBytes(kMark / 2));
}

bool BuildVm::isName(std::string_view name)
{
    if (!name.starts_with(kStart) || name.size() < kStart.size() + 1 + 1 + kMark)
    {
        return false;
    }

    const std::string_view mark = name.substr(name.size() - kMark);
    const std::string_view pool = name.substr(kStart.size(), name.size() - kStart.size() - kMark - 1);

    const auto hex = [](char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    };

    return name[name.size() - kMark - 1] == '-' && PoolSettings::validName(pool) && std::ranges::all_of(mark, hex);
}

std::string BuildVm::stageName(Stage stage)
{
    return std::string(std::ranges::find(kStages, stage, &std::pair<Stage, std::string_view>::first)->second);
}

bool BuildVm::stageFrom(std::string_view name, Stage* out)
{
    const auto it = std::ranges::find(kStages, name, &std::pair<Stage, std::string_view>::second);

    if (it == kStages.end())
    {
        return false;
    }

    *out = it->first;

    return true;
}

} // namespace updraft::build_pool
