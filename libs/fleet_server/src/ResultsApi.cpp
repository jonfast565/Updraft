#include "ResultsApi.h"

#include "FleetFields.h"
#include "Replies.h"
#include "RolloutResults.h"
#include "ScheduleList.h"
#include "updraft/base/Text.h"

#include <algorithm>

using updraft::base::Json;
using updraft::base::Time;
using updraft::http::HttpServer;

bool ResultsApi::handle(const ResponderPtr& s, const Request& r)
{
    if (r.path == "/admin/jobs")
    {
        return jobs(s, r);
    }

    if (r.path == "/admin/schedules")
    {
        return schedules(s, r);
    }

    if (r.path == "/admin/rollout")
    {
        return rollout(s, r);
    }

    if (r.path.starts_with("/admin/commands/"))
    {
        return command(s, r);
    }

    return r.path.starts_with("/admin/machines/") && r.path.find("/installs") != std::string::npos && installs(s, r);
}

// /admin/commands/<id>/machines, .../script, .../envelope, .../runs and /admin/commands/<id>/output?machine=&after=
bool ResultsApi::command(const ResponderPtr& s, const Request& r)
{
    const std::vector<std::string> parts =
        updraft::base::Text::split(r.path.substr(std::string("/admin/commands/").size()), '/');

    if (parts.size() != 2 || (parts[1] != "machines" && parts[1] != "output" && parts[1] != "script" &&
                              parts[1] != "envelope" && parts[1] != "runs"))
    {
        return false;
    }

    if (!Replies::isGet(s, r))
    {
        return true;
    }

    const std::string machine = r.query.value("machine");

    if ((parts[1] == "output" || (parts[1] == "runs" && !machine.empty())) && !FleetFields::machineId(machine))
    {
        s->sendJson(400, Replies::message(false, "machine must be a machine id"));
        return true;
    }

    const auto after = Replies::after(s, r);

    if (!after)
    {
        return true;
    }

    auto out = parts[1] == "machines"   ? m_around.commands.results().machines(parts[0])
               : parts[1] == "script"   ? m_around.commands.script(parts[0])
               : parts[1] == "runs"     ? m_around.commands.results().runs(parts[0], machine)
               : parts[1] == "envelope" ? m_around.commands.envelope(parts[0])
                                        : m_around.commands.results().output(parts[0], machine, *after);

    if (out && parts[1] != "machines" && parts[1] != "runs")
    {
        m_around.audit.read(parts[1] + "-read", parts[0], parts[1] == "output" ? machine : std::string(), Time::now());
    }

    if (out && (parts[1] == "machines" || parts[1] == "output") && m_around.commands.automatic(parts[0]))
    {
        out->set("automatic", true);
    }

    if (!out)
    {
        out = m_around.removed.commandAnswer(parts[0]);
    }

    if (!out)
    {
        s->sendJson(404, Replies::message(false, "unknown command"));
        return true;
    }

    if (parts[1] == "machines")
    {
        m_around.removed.annotateMachines(parts[0], &*out);
    }

    if (parts[1] == "output")
    {
        m_around.removed.annotateOutput(parts[0], machine, &*out);
    }

    s->sendJson(200, out->set("ok", true));
    return true;
}

// /admin/machines/<id>/installs and /admin/machines/<id>/installs/<log>/output?after=
bool ResultsApi::installs(const ResponderPtr& s, const Request& r)
{
    const std::vector<std::string> parts =
        updraft::base::Text::split(r.path.substr(std::string("/admin/machines/").size()), '/');
    const bool list = parts.size() == 2 && parts[1] == "installs";
    const bool output = parts.size() == 4 && parts[1] == "installs" && parts[3] == "output";

    if ((!list && !output) || !FleetFields::machineId(parts[0]))
    {
        return false;
    }

    if (!Replies::isGet(s, r))
    {
        return true;
    }

    const auto after = Replies::after(s, r);

    if (!after)
    {
        return true;
    }

    auto out = list ? std::optional<Json>(m_around.commands.installLogs().installs(parts[0]))
                    : m_around.commands.installLogs().installOutput(parts[0], parts[2], *after);

    if (out && output)
    {
        m_around.audit.read("install-log-read", parts[2], parts[0], Time::now());
    }

    if (!out)
    {
        out = m_around.removed.installAnswer(parts[0], parts[2]);
    }

    if (!out)
    {
        s->sendJson(404, Replies::message(false, "unknown install log"));
        return true;
    }

    if (list)
    {
        m_around.removed.annotateInstalls(parts[0], &*out);
    }

    if (output)
    {
        m_around.removed.annotateOutput(parts[2], parts[0], &*out);
    }

    s->sendJson(200, out->set("ok", true));
    return true;
}

// /admin/jobs[?machine=], one or several with a comma between
bool ResultsApi::jobs(const ResponderPtr& s, const Request& r)
{
    if (!Replies::isGet(s, r))
    {
        return true;
    }

    constexpr std::size_t kMostMachines = 100;
    const std::string named = r.query.value("machine");
    const std::vector<std::string> machines =
        named.empty() ? std::vector<std::string>() : updraft::base::Text::split(named, ',');

    if (machines.size() > kMostMachines || !std::ranges::all_of(machines, FleetFields::machineId))
    {
        s->sendJson(400, Replies::message(false, "machine must be a machine id, or up to 100 with commas between"));
        return true;
    }

    Json out = m_around.commands.jobs(machines);

    m_around.removed.annotateJobs(&out);
    s->sendJson(200, out.set("ok", true));
    return true;
}

bool ResultsApi::schedules(const ResponderPtr& s, const Request& r)
{
    if (!Replies::isGet(s, r))
    {
        return true;
    }

    s->sendJson(200, ScheduleList(m_around.db).list(Time::now(), r.query.value("ended") == "1").set("ok", true));
    return true;
}

// /admin/rollout?product=&version=&after= or ?commands=a,b
bool ResultsApi::rollout(const ResponderPtr& s, const Request& r)
{
    if (!Replies::isGet(s, r))
    {
        return true;
    }

    const std::string product = r.query.value("product");
    const std::string version = r.query.value("version");
    const std::string commands = r.query.value("commands");
    const auto after = Replies::after(s, r);

    if (!after)
    {
        return true;
    }

    const std::vector<std::string> ids =
        commands.empty() ? std::vector<std::string>() : updraft::base::Text::split(commands, ',');

    if (ids.size() > RolloutResults::kMaxCommands || product.empty() != version.empty())
    {
        s->sendJson(400, Replies::message(false, "expected product and version, or at most 100 commands"));
        return true;
    }

    const RolloutResults results(m_around.db);
    Json out =
        product.empty() ? results.commands(ids, Time::now()) : results.version(product, version, *after, Time::now());

    s->sendJson(200, out.set("ok", true));
    return true;
}
