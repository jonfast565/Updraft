#include "updraft/agent/SelfService.h"

#include "updraft/agent/Reboot.h"
#include "updraft/base/Time.h"
#include "updraft/model/FleetAdvice.h"

#include <thread>
#include <utility>

namespace updraft::agent {

using base::Json;
using base::SystemStats;
using ipc::Reply;

namespace {
constexpr const char *kAdvice = "self_service.advice";
}

SelfService::SelfService(io::Scheduler &scheduler, const AgentConfig::SelfServe &config, Host host)
    : m_config(config), m_host(std::move(host)),
      m_look(scheduler, kFresh, [this] {
          m_before = DiskCollector::keepAsleep(m_look.last()->disks, m_before);
          m_at = base::Time::toIso(base::Time::now());
          m_host.tell("healthChanged");
      }, [this](const std::function<bool()> &cancelled) { return look(cancelled); })
{
    if (!m_host.restartWanted) m_host.restartWanted = &Reboot::wanted;
}

std::optional<Reply> SelfService::handle(const std::string &method, const Json &)
{
    if (method == "selfService") return Reply::ok(Json().set("health", m_config.health));
    if (method == "health") return m_config.health ? Reply::ok(health()) : Reply::fail("off");
    return std::nullopt;
}

// ---------- health ----------

// Over a moment: what the processors did since the machine started says nothing about now.
double SelfService::load(const std::function<bool()> &cancelled)
{
    const auto before = SystemStats::cpuTimes();
    for (int i = 0; i < 10 && !cancelled(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    return SystemStats::cpuPercent(before, SystemStats::cpuTimes());
}

SelfService::Look SelfService::look(const std::function<bool()> &cancelled) const
{
    Look l;
    l.cpu = load(cancelled);                                   // before the tools below make work
    l.memory = SystemStats::memory();
    l.restart = m_host.restartWanted();
    l.uptime = BootMark::now().uptimeMs / 1000;
    l.disks = m_host.disks(cancelled);
    return l;
}

Json SelfService::health()
{
    const bool fresh = m_look.refresh(base::Time::now());
    Json o = Json().set("looking", !fresh).set("advice", advice());
    if (!m_look.last()) return o;
    const Look &l = *m_look.last();
    o.set("at", m_at).set("disks", m_before.toJson()).set("uptime_s", l.uptime).set("restart", l.restart || (m_host.restartPlanned && m_host.restartPlanned()));
    if (l.cpu >= 0) o.set("cpu_percent", l.cpu);
    if (l.memory.valid()) o.set("memory", Json().set("used_gb", SystemStats::gigabytes(l.memory.usedBytes)).set("total_gb", SystemStats::gigabytes(l.memory.totalBytes)));
    return o;
}

// {"at", "items"}; null when the fleet never said anything about this.
Json SelfService::advice() const
{
    const auto kept = Json::parse(m_host.setting(kAdvice));
    return kept && kept->isObject() && FleetAdvice::read((*kept)["items"]) ? *kept : Json();
}

void SelfService::alone()
{
    if (!m_host.setting(kAdvice).empty()) m_host.keep(kAdvice, {});
}

void SelfService::advised(const Json &answer)
{
    if (!answer.contains("advice")) return;
    const auto a = FleetAdvice::read(answer["advice"]);
    if (!a) return;
    const Json items = a->toJson();
    const bool same = advice()["items"].dump() == items.dump();
    m_host.keep(kAdvice, Json().set("at", base::Time::toIso(base::Time::now())).set("items", items).dump());
    if (!same) m_host.tell("healthChanged");
}

} // namespace updraft::agent
