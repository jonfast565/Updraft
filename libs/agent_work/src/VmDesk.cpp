#include "updraft/agent_work/VmDesk.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_config/NetbootConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/state/StateDb.h"

#include <cstddef>
#include <utility>

namespace updraft::agent
{

VmDesk::VmDesk(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, CommandReports& reports, Host host)
    : m_config(config),
      m_db(db),
      m_scheduler(scheduler),
      m_reports(reports),
      m_host(std::move(host))
{}

std::string VmDesk::refusal(const fleet::Vms& vms) const
{
    if (!m_config.vms.enabled)
    {
        return "vms-off";
    }

    return m_runner ? m_runner->refusal(vms) : "start";
}

bool VmDesk::start(const fleet::Command& command)
{
    return refusal(command.vms).empty() && m_runner->start(command.id, command.vms);
}

// The iPXE loaders a VM's boot disk may carry: the owner's netboot pins, by architecture, when the file in the
// downloads folder still has the pinned hash.
std::map<std::string, std::string> VmDesk::loaders() const
{
    std::map<std::string, std::string> out;
    const NetbootConfig& config = m_config.netboot;

    if (!config.enabled)
    {
        return out;
    }

    for (const auto& [arch, pin] : { std::pair{ "arm64", config.ipxeArm64 }, std::pair{ "amd64", config.ipxeEfi } })
    {
        if (pin.empty())
        {
            continue;
        }

        const std::string path = base::Fs::utf8(base::Fs::path(m_config.downloads.dir) / pin.name);
        const auto digest = base::Sha256::file(path);
        if (digest && base::Crypto::toHex(*digest) == pin.sha256)
        {
            out[arch] = path;
        }
    }

    return out;
}

void VmDesk::bootChanged()
{
    if (m_runner)
    {
        m_runner->setBoot(m_config.netboot.baseUrl() + "/boot.ipxe", loaders());
    }
}

void VmDesk::begin()
{
    if (!m_config.vms.enabled)
    {
        m_db.setSetting("vms.running", {});
        return;
    }

    VmRunner::Options options;
    options.config = m_config.vms;
    options.userScope = m_config.scope == Scope::User;
    options.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;

    const NetbootConfig& config = m_config.netboot;
    if (config.enabled && !config.address.empty())
    {
        options.bootUrl = config.baseUrl() + "/boot.ipxe"; // none yet: a boot helper has still to name the network
    }

    options.ipxeFor = loaders();

    VmRunner::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        m_reports.output(id, c);
    };

    host.result =
        [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        m_reports.endedAs("vm", id, outcome, code, detail);
        m_host.changed();
    };

    host.save = [this](const std::string& registry)
    {
        m_db.setSetting("vms.registry", registry);
    };

    host.running = [this](const std::string& id)
    {
        m_db.setSetting("vms.running", id);
    };

    host.log = m_host.record;

    m_runner =
        std::make_unique<VmRunner>(m_scheduler, std::move(options), std::move(host), m_db.setting("vms.registry"));
    m_runner->resume(m_db.setting("vms.running"));
    m_runner->look();
}

} // namespace updraft::agent
