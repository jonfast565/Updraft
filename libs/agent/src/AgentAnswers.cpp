#include "updraft/agent/AgentAnswers.h"

#include "updraft/agent/TaskRunner.h"
#include "updraft/base/Time.h"

#include "updraft/agent/MachineCopy.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/machine_care/StoredValues.h"
#include "updraft/model/Policy.h"
#include "updraft/state/StateDb.h"

#include <filesystem>
#include <optional>
#include <utility>

namespace updraft::agent
{

using Version = base::Version;

base::Json AgentAnswers::products(const std::vector<ProductConfig>& all) const
{
    base::Json array = base::Json::Array{};

    for (const ProductConfig& pc : all)
    {
        array.push(productJson(pc));
    }

    return array;
}

// Its setup keeps a package only when its script offers Change. One of another version would put that version back.
std::string AgentAnswers::changeableDir(const ProductConfig& pc) const
{
    const auto product = m_of.db.product(pc.name);
    std::string dir = m_of.db.setting("dir." + pc.name);

    if (dir.empty())
    {
        dir = pc.installDir;
    }

    if (!product || product->installedVersion.empty() || pc.self || dir.empty())
    {
        return {};
    }

    const std::string record = dir + "/.updraft";

    if (std::error_code ec; !std::filesystem::is_regular_file(base::Fs::path(record + "/setup.upkg"), ec))
    {
        return {};
    }

    const auto text = base::Fs::readRegular(record + "/state.json", 1 << 20);
    const auto state = text ? base::Json::parse(*text) : std::nullopt;

    return state && (*state)["version"].asString() == product->installedVersion ? dir : std::string();
}

base::Json AgentAnswers::productJson(const ProductConfig& pc) const
{
    const auto rec = m_of.db.product(pc.name);
    base::Json json;

    json.set("name", pc.name)
        .set("channel", rec && !rec->channel.empty() ? rec->channel : pc.channel)
        .set("installed", rec ? rec->installedVersion : std::string())
        .set("previous", rec ? rec->previousVersion : std::string())
        .set("state", rec ? rec->state : std::string("idle"));

    if (const Resolution* last = m_of.releases.resolution(pc.name))
    {
        const Resolution& resolution = *last;
        static const char* names[] = { "none", "install", "upgrade", "downgrade", "blocked" };

        // The resolution is from the last check; what is installed may have changed since (a job has just
        // installed the target). Compare the target with what is installed now, so the list never says
        // "update available" for the version that is already there.
        Resolution::Action action = resolution.action;

        const auto installed =
            rec && !rec->installedVersion.empty() ? Version::parse(rec->installedVersion) : std::nullopt;
        if (resolution.target && action != Resolution::Action::Blocked)
        {
            action = !installed                         ? Resolution::Action::Install
                     : *installed == *resolution.target ? Resolution::Action::None
                     : *installed < *resolution.target  ? Resolution::Action::Upgrade
                                                        : Resolution::Action::Downgrade;
        }

        json.set("action", names[int(action)]);

        if (resolution.target)
        {
            json.set("target", resolution.target->toString());
        }

        json.set("reason", resolution.reason);

        if (resolution.needsPerson)
        {
            json.set("needsPerson", true);
        }
    }

    json.set("installMode", m_of.releases.installMode(pc.name));
    json.set("repairable", rec && !rec->installedVersion.empty() && !pc.self);

    if (const std::string dir = changeableDir(pc); !dir.empty())
    {
        json.set("changeDir", dir);
    }

    if (const PendingRelease release = m_of.releases.pending(pc.name); !release.empty())
    {
        json.set("pending", release.json());
    }

    if (const std::string setting = m_of.db.setting("skip." + pc.name); !setting.empty())
    {
        json.set("skipped", setting);
    }

    return json;
}

base::Json AgentAnswers::status(const Now& now) const
{
    base::Json json;

    json.set("paused", now.paused)
        .set("checking", m_of.policy.checking())
        .set("queued", int(m_of.installs.queue().size()))
        .set("state", m_of.installs.job() ? "working" : (m_of.policy.checking() ? "checking" : "idle"))
        .set("machineId", m_of.config.machineId)
        .set("platform", m_of.config.platform);

    if (const auto serial = m_of.db.currentPolicySerial())
    {
        json.set("policySerial", double(*serial));
    }

    if (const auto policy = Policy::fromJson(m_of.db.currentPolicyJson()); policy && policy->expires)
    {
        json.set("policyExpires", StoredValues::timeText(*policy->expires));
    }

    if (const auto last = m_of.policy.last())
    {
        json.set("lastCheck", StoredValues::timeText(*last));
    }

    if (!m_of.policy.problem().empty())
    {
        json.set("lastCheckError", m_of.policy.problem());
    }

    if (m_of.policy.nothingYet())
    {
        json.set("nothingPublished", true);
    }

    if (!now.deferral.empty())
    {
        json.set("deferred", now.deferral);
    }

    if (!m_of.identity.joined() && MachineCopy::isCopy(m_of.config.stateDir))
    {
        json.set("copiedVm", true); // why it has to join
    }

    json.set("maintenanceWindow", m_of.config.maintenanceWindow.enabled);
    json.set("source", m_of.source.describe()); // never the credentials

    if (!m_of.config.report.url.empty())
    {
        json.set("reportsQueued", double(m_of.db.pendingReportCount()));
    }

    if (!now.restart.isNull())
    {
        json.set("restart", now.restart);
    }

    if (const InstallJob* running = m_of.installs.job())
    {
        base::Json job;

        job.set("id", running->id)
            .set("product", running->spec.product)
            .set("kind", running->spec.kind)
            .set("version", running->spec.version)
            .set("phase", running->phase);
        json.set("job", std::move(job));
    }

    return json;
}

base::Json AgentAnswers::history(int limit) const
{
    base::Json array = base::Json::Array{};

    for (const EventRecord& e : m_of.db.recentEvents(limit))
    {
        base::Json json;

        json.set("ts", e.ts ? base::Time::toIso(*e.ts) : std::string())
            .set("level", e.level)
            .set("product", e.product)
            .set("message", e.message);
        array.push(std::move(json));
    }

    return array;
}

base::Json AgentAnswers::jobs(int limit) const
{
    base::Json array = base::Json::Array{};

    for (const JobRecord& j : m_of.db.recentJobs(limit))
    {
        base::Json json;

        json.set("job", j.id)
            .set("product", j.product)
            .set("kind", j.kind)
            .set("from", j.fromVer)
            .set("version", j.toVer)
            .set("state", j.state)
            .set("phase", j.phase)
            .set("progress", j.progress)
            .set("error", j.error)
            .set("started", j.started ? base::Time::toIso(*j.started, true) : std::string())
            .set("seconds", j.seconds());

        if (j.finished)
        {
            json.set("finished", base::Time::toIso(*j.finished, true));
        }

        array.push(std::move(json));
    }

    return array;
}

base::Json AgentAnswers::schedules(const TaskRunner* tasks, base::TimePoint now)
{
    base::Json list = base::Json::Array{};

    if (!tasks)
    {
        return list;
    }

    for (const fleet::TaskBook::Coming& c : tasks->book().coming(now))
    {
        base::Json one = base::Json().set("id", c.id).set("name", c.name);

        if (c.next)
        {
            one.set("next", base::Time::toIso(*c.next));
        }

        list.push(std::move(one));
    }

    return list;
}

} // namespace updraft::agent
