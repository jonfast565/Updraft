#include "VmsRig.h"

#include "FakeHost.h"
#include "support/TestLoop.h"
#include "updraft/agent_work/VmRunner.h"
#include "updraft/base/Fs.h"

#include <memory>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

vm_hosts::VmSettings VmsRig::gate()
{
    vm_hosts::VmSettings vms;
    vms.enabled = true;
    vms.hypervisors = { "fusion", "utm" };

    vms.templates =
    {
        {
            "debian-base",
            "/vms/base.vmwarevm/base.vmx"
        }
    };

    vms.networks =
    {
        {
            "lab",
            {
                .places = { { "fusion", "vmnet1" }, { "utm", "host" } }
            }
        },
        {
            "fusion-only",
            {
                .places = { { "fusion", "nat" } }
            }
        }
    };

    vms.maxVms = 3;
    return vms;
}

VmsRig::VmsRig(vm_hosts::VmSettings config, bool user, const std::string& saved, std::shared_ptr<FakeHost> fusionHost)
{
    if (fusionHost)
    {
        fusion = fusionHost;
    }

    proxmox->volumes = true;

    VmRunner::Options options;
    options.config = std::move(config);
    options.config.dir = dir.path();
    options.userScope = user;
    options.shutdownSeconds = 1;

    options.imageTool = [this](const std::string&, const std::vector<std::string>& a)
    {
        base::Process::Outcome done;
        done.started = true;
        done.exitCode = 0;

        if (a[0] == "info")
        {
            done.output = R"({"filename":")" + a.back() + R"(","format":"qcow2","actual-size":1000,"virtual-size":)" +
                          imageBytes + "}";
        }
        else
        {
            REQUIRE(base::Fs::writeFileAtomic(a[0] == "create" ? a[4] : a.back(), "disk"));
        }

        return done;
    };

    options.hosts =
    {
        {
            "fusion",
            fusion
        },
        {
            "utm",
            utm
        },
        {
            "proxmox",
            proxmox
        }
    };

    VmRunner::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        output[id] += c.data;
    };

    host.result =
        [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        results[id] = { outcome, code, detail };
    };

    host.save = [this](const std::string& r)
    {
        registry = r;
    };

    host.running = [this](const std::string& id)
    {
        running = id;
    };

    runner = std::make_unique<VmRunner>(test::TestLoop::loop(), std::move(options), std::move(host), saved);
}
