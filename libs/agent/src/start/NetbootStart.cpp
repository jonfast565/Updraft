#include "NetbootStart.h"

#include "updraft/agent_work/NetbootDesk.h"
#include "updraft/agent_work/VmDesk.h"
#include "updraft/boot_net/BootNetwork.h"
#include "updraft/io/Reactor.h"

#include <utility>

namespace updraft::agent
{

void NetbootStart::start(const PartContext& c, std::unique_ptr<NetbootDesk>& part, io::Reactor* reactor,
                         const std::unique_ptr<VmDesk>& vms)
{
    NetbootDesk::Host host;

    host.network = [&c, &vms](const boot_net::BootNetwork& network)
    {
        static_cast<boot_net::BootNetwork&>(c.config.netboot) = network;

        if (vms)
        {
            vms->bootChanged();
        }
    };

    host.record = [&c](const std::string& level, const std::string& text)
    {
        c.voice.record(level, {}, text);
    };

    host.log = [&c](const std::string& level, const std::string& text)
    {
        c.voice.log(level, {}, text);
    };

    part = std::make_unique<NetbootDesk>(c.config, c.db, c.scheduler, reactor, *c.told, std::move(host));

    part->begin();
}

} // namespace updraft::agent
