#include "updraft/swap/SwapDir.h"

#include "SwapFiles.h"
#include "updraft/base/Fs.h"
#include "updraft/swap/SwapPlan.h"
#include "updraft/swap/SwapState.h"
#include "updraft/uds/Files.h"

namespace updraft::selfswap
{

using base::Fs;
using base::Json;

std::string SwapDir::packageLog(const std::string& format, bool goingBack) const
{
    return Fs::cleanPath(path + (goingBack ? "/../update-back-" : "/../update-") + format + ".log");
}

std::string SwapDir::helperCopy() const
{
#ifdef _WIN32
    return path + "/updraft-swap.exe";
#else
    return path + "/updraft-swap";
#endif
}

// Atomic (temporary + rename) and synced; the same layout as before, so a helper of either build reads it.
bool SwapDir::writeJsonDurable(const std::string& path, const Json& o, std::string* err)
{
    std::string why;

    if (Fs::writeFileAtomic(path, o.dumpPretty(), Fs::Access::KeepOrShared, &why) && uds::Files::syncFile(path, &why))
    {
        return true;
    }

    if (err)
    {
        *err = why;
    }

    return false;
}

std::optional<Json> SwapDir::readJson(const std::string& path)
{
    const auto text = Fs::readFile(path, std::size_t(64) << 20);

    if (!text)
    {
        return std::nullopt;
    }

    auto parsed = Json::parse(*text);

    if (!parsed || !parsed->isObject())
    {
        return std::nullopt;
    }

    return parsed;
}

bool SwapDir::writePlan(const SwapPlan& p, std::string* err) const
{
    return writeJsonDurable(plan(), p.toJson(), err);
}

std::optional<SwapPlan> SwapDir::readPlan(std::string* err) const
{
    const auto json = readJson(plan());

    if (!json)
    {
        if (err)
        {
            *err = "cannot read " + plan();
        }

        return std::nullopt;
    }

    return SwapPlan::fromJson(*json, err);
}

bool SwapDir::writeState(const SwapState& s, std::string* err) const
{
    return writeJsonDurable(state(), s.toJson(), err);
}

std::optional<SwapState> SwapDir::readState() const
{
    const auto json = readJson(state());

    if (!json)
    {
        return std::nullopt;
    }

    return SwapState::fromJson(*json);
}

bool SwapDir::exists() const
{
    return SwapFiles::exists(plan());
}

} // namespace updraft::selfswap
