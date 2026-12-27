#include "VmsRig.h"

#include "FakeHost.h"
#include "support/TestLoop.h"
#include "updraft/agent/VmRunner.h"
#include "updraft/base/Fs.h"

#include <memory>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

AgentConfig::Vms VmsRig::gate()
{
    AgentConfig::Vms g;
    g.enabled = true;
    g.hypervisors = { "fusion", "utm" };

    g.templates =
    {
        {
            "debian-base",
            "/vms/base.vmwarevm/base.vmx"
        }
    };

    g.networks =
    {
        {
            "lab",
            { "vmnet1", "host" }
        },
        {
            "fusion-only",
            { "nat", "" }
        }
    };

    g.maxVms = 3;
    return g;
}

VmsRig::VmsRig(AgentConfig::Vms config, bool user, const std::string& saved, std::shared_ptr<FakeHost> fusionHost)
{
    if (fusionHost)
    {
        fusion = fusionHost;
    }

    VmRunner::Options o;
    o.config = std::move(config);
    o.config.dir = dir.path();
    o.userScope = user;
    o.imageTool = [this](const std::string&, const std::vector<std::string>& a)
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

    o.hosts =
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

    VmRunner::Host h;
    h.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        output[id] += c.data;
    };

    h.result =
        [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        results[id] = { outcome, code, detail };
    };

    h.save = [this](const std::string& r)
    {
        registry = r;
    };

    h.running = [this](const std::string& id)
    {
        running = id;
    };

    runner = std::make_unique<VmRunner>(test::TestLoop::loop(), std::move(o), std::move(h), saved);
}
