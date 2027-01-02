#include "PoolForm.h"

#include "Make.h"
#include "updraft/fleet/PoolSettings.h"
#include "VmRules.h"

namespace updraft::settings
{

using base::Json;
using fleet::PoolSettings;

std::string PoolForm::words(const Json& pool)
{
    std::string why;
    const auto read = PoolSettings::read(pool, &why);

    return read ? read->organization + ", " + std::to_string(read->atOnce) + " at a time" : std::string();
}

SettingShape PoolForm::shape()
{
    const auto name = [](const std::string& t)
    {
        return std::string(PoolSettings::validName(t) ? "" : "At most 16 lower-case letters, digits and dashes.");
    };

    const auto organization = [](const std::string& t)
    {
        return std::string(PoolSettings::validOrganization(t) ? "" : "As in github.com/<organization>.");
    };

    const auto group = [](const std::string& t)
    {
        return std::string(PoolSettings::validGroup(t) ? "" : "At most 64 characters.");
    };

    const auto label = [](const std::string& t)
    {
        return std::string(PoolSettings::validLabel(t) ? "" : "Letters, digits, - _ and .");
    };

    SettingShape out;
    out.layout = SettingShape::Named;
    out.entry = "Build pool";
    out.most = int(PoolSettings::kMaxPools);
    out.nameProblem = name;
    out.fresh =
        Json().set("waiting", 1).set("at_once", 2).set("cpus", 2).set("memory_mib", 4096).set("max_minutes", 120);

    out.parts =
    {
        Make::text("template", "Template", &VmRules::name, "One of the machine's templates.", true),
        Make::text("network", "Network", &VmRules::name, "One of the machine's networks.", true),
        Make::number("waiting", "Ready and waiting", 0, PoolSettings::kMaxAtOnce, "VMs that wait for a job."),
        Make::number("at_once", "At most at a time", 1, PoolSettings::kMaxAtOnce, "All of them together."),
        Make::number("cpus", "Processors of each", 1, 64),
        Make::number("memory_mib", "Memory of each (MiB)", 512, 262144),
        Make::number("max_minutes", "Longest job (min)", 5, 24 * 60, "Then its VM is deleted."),
        Make::text("github.organization", "GitHub organization", organization, "", true),
        Make::text("github.runner_group", "Runner group", group, "Empty: Default."),
        Make::lines("github.labels", "Labels", label, "What a workflow names in runs-on, one on each line.",
                    true)
    };

    out.problem = [](const Json& all)
    {
        std::string why;

        return PoolSettings::readAll(all, &why) ? std::string() : why;
    };

    out.words = &PoolForm::words;

    return out;
}

} // namespace updraft::settings
