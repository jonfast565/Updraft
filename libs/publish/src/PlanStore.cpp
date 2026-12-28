#include "updraft/publish/PlanStore.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Fs.h"
#include "updraft/rollout/PlanCodec.h"

#include <algorithm>
#include <filesystem>

namespace updraft::publish
{

using rollout::Plan;
using rollout::PlanCodec;

std::string PlanStore::defaultDir()
{
    return base::AppPaths::userDataHome() + "/updraft-fleet/rollouts";
}

std::vector<PlanStore::Entry> PlanStore::list() const
{
    std::vector<Entry> plans;
    std::vector<Entry> refused;

    std::error_code ec;
    for (const auto& f : std::filesystem::directory_iterator(base::Fs::path(m_dir), ec))
    {
        const std::string name = base::Fs::utf8(f.path().filename());

        if (!name.ends_with(".json"))
        {
            continue;
        }

        Entry entry
        {
            name,
            std::nullopt,
            {}
        };

        entry.plan = load(name.substr(0, name.size() - 5), &entry.error);
        (entry.plan ? plans : refused).push_back(std::move(entry));
    }

    const auto isBefore = [](const Entry& a, const Entry& b)
    {
        return a.plan->created != b.plan->created ? a.plan->created > b.plan->created : a.file < b.file;
    };

    std::ranges::sort(plans, isBefore);

    const auto byFile = [](const Entry& a, const Entry& b)
    {
        return a.file < b.file;
    };

    std::ranges::sort(refused, byFile);
    plans.insert(plans.end(), refused.begin(), refused.end());
    return plans;
}

std::optional<Plan> PlanStore::load(const std::string& id, std::string* why) const
{
    std::string bad;

    if (id.empty() || id.find_first_of("/\\:") != std::string::npos)
    {
        if (why)
        {
            *why = "'" + id + "' is not a plan id";
        }

        return std::nullopt;
    }

    const auto text = base::Fs::readFile(path(id), PlanCodec::kMaxBytes, &bad);
    auto plan = text ? PlanCodec::decode(*text, &bad) : std::nullopt;

    if (plan && plan->id != id)
    {
        bad = "the file is named " + id + " but holds " + plan->id;
        plan.reset();
    }

    if (!plan && why)
    {
        *why = bad;
    }

    return plan;
}

bool PlanStore::save(Plan* p, std::string* why) const
{
    const auto refuse = [why](std::string reason)
    {
        if (why)
        {
            *why = std::move(reason);
        }

        return false;
    };

    const bool exists = base::Fs::existsAny(path(p->id));
    std::string bad;

    if (exists || p->revision > 0)
    {
        const auto onDisk = load(p->id, &bad);

        if (!onDisk)
        {
            return refuse("the saved plan can't be read any more: " + bad);
        }

        if (onDisk->revision != p->revision)
        {
            return refuse("the plan was changed somewhere else in the meantime; look at it again");
        }
    }

    Plan next = *p;

    ++next.revision;

    const std::string text = PlanCodec::encode(next);

    if (!PlanCodec::decode(text, &bad))
    {
        return refuse(bad);
    }

    if (!base::Fs::makeDirs(m_dir, &bad) ||
        !base::Fs::writeFileAtomic(path(p->id), text, base::Fs::Access::Private, &bad))
    {
        return refuse("can't save the plan: " + bad);
    }

    *p = std::move(next);

    return true;
}

bool PlanStore::remove(const std::string& id, std::string* why) const
{
    if (!load(id, why))
    {
        return false;
    }

    if (base::Fs::remove(path(id)))
    {
        return true;
    }

    if (why)
    {
        *why = "can't delete the plan's file";
    }

    return false;
}

} // namespace updraft::publish
