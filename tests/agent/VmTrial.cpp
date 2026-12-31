#include "VmTrial.h"

#include "support/Test.h"
#include "support/TestLoop.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/fleet/Vms.h"
#include "updraft/vm_hosts/LibvirtHost.h"
#include "updraft/vm_hosts/QemuHost.h"
#include "updraft/vm_hosts/VmHosts.h"

#include <filesystem>
#include <utility>

using namespace updraft;
using agent::VmRunner;
using fleet::VmEntry;

VmTrial::VmTrial(const std::string& hypervisor)
    : m_hypervisor(hypervisor),
      m_prefix("trial-" + vm_hosts::LibvirtHost::newUuid().substr(0, 6) + "-")
{
    const std::map<std::string, std::string> places
    {
        {
            "qemu",
            "user"
        },
        {
            "virtualbox",
            "nat"
        },
        {
            "fusion",
            "nat"
        }
    };

    m_settings.enabled = true;
    m_settings.pictures = true;
    m_settings.hypervisors = { hypervisor };
    m_settings.dir = m_dir.path() + "/vms";

    m_settings.networks =
    {
        {
            "lab",
            {
                .places = { { hypervisor, places.at(hypervisor) } }
            }
        }
    };

    m_settings.qemu = vm_hosts::QemuHost::defaultFolder(); // as ConfigReader does
    m_settings.qemuImg = m_settings.qemu + "/qemu-img";

    const std::string image = m_dir.path() + "/small.qcow2";

    REQUIRE(
        vm_hosts::VmHost::processExec(60000)(m_settings.qemuImg, { "create", "-f", "qcow2", image, "1G" }).exitCode ==
        0);

    m_settings.images["small"] =
    {
        image,
        "qcow2",
        {},
        {}
    };

    m_host = vm_hosts::VmHosts::real(hypervisor, m_settings);
    REQUIRE(m_host);
    restart();
}

VmTrial::~VmTrial()
{
    const auto owned = m_runner->owned();

    m_runner.reset();

    for (const auto& vm : owned)
    {
        (void)m_host->stop(vm.id);
        (void)m_host->remove(vm.id);
    }
}

void VmTrial::restart()
{
    m_runner.reset();

    VmRunner::Options options;
    options.config = m_settings;

    VmRunner::Host host;

    host.chunk = [this](const std::string&, const agent::ScriptChunk& c)
    {
        m_output += c.data;
    };

    host.result =
        [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        m_results[id] = { outcome, code, detail };
    };

    host.save = [this](const std::string& registry)
    {
        m_registry = registry;
    };

    m_runner = std::make_unique<VmRunner>(test::TestLoop::loop(), std::move(options), std::move(host), m_registry);
}

VmEntry VmTrial::entry(VmEntry::Op op, const std::string& name) const
{
    VmEntry entry;
    entry.op = op;
    entry.name = name;

    return entry;
}

VmEntry VmTrial::create(const std::string& name, int number) const
{
    VmEntry entry = copy(name, {}, number);
    entry.spec = fleet::VmSpec{};
    entry.spec->arch = VmRunner::nativeArch();
    entry.spec->memoryMib = 1024;
    entry.spec->diskGib = 2;

    return entry;
}

VmEntry VmTrial::copy(const std::string& name, const std::string& of, int number) const
{
    VmEntry entry;
    entry.name = name;
    entry.hypervisor = m_hypervisor;
    entry.copyOf = of;
    entry.mac = "00:50:56:00:12:3" + std::to_string(number);
    entry.network = "lab";
    entry.boot = "disk";

    return entry;
}

std::string VmTrial::refusal(const VmEntry& entry) const
{
    return m_runner->refusal({ { entry } });
}

std::vector<std::string> VmTrial::run(std::vector<VmEntry> entries)
{
    const std::string id = "c" + std::to_string(++m_commands);

    UPDRAFT_COMPARE(m_runner->refusal({ entries }), std::string());
    REQUIRE(m_runner->start(id, { std::move(entries) }));
    UPDRAFT_TRY(m_results.contains(id), 180000);
    return m_results[id];
}

void VmTrial::does(std::vector<VmEntry> entries)
{
    const auto said = run(std::move(entries));

    const std::string all = said[0] + " " + said[1] + " " + said[2] + "\n" + m_output;

    REQUIRE_MESSAGE(said[0] == "applied", all);
}

vm_hosts::VmPower VmTrial::power(const std::string& name) const
{
    for (const auto& vm : m_runner->owned())
    {
        if (vm.name == name)
        {
            return m_host->power(vm.id);
        }
    }

    return vm_hosts::VmPower::Unknown;
}

std::string VmTrial::pictureType(const std::string& name) const
{
    VmRunner::Picture take;
    std::string image;

    UPDRAFT_COMPARE(m_runner->picture(name, &take), std::string());
    UPDRAFT_COMPARE(take(&image), std::string());
    return VmRunner::pictureType(image);
}

std::string VmTrial::left() const
{
    std::string out;

    std::error_code gone;
    for (const auto& file : std::filesystem::recursive_directory_iterator(base::Fs::path(m_settings.dir), gone))
    {
        out += base::Fs::utf8(file.path()) + "\n";
    }

    return out;
}
