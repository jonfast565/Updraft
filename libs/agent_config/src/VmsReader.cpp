#include "VmsReader.h"

#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_config/WakeLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Idn.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/certs/Certificate.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/FilesGrant.h"
#include "updraft/fleet/ManageGrant.h"
#include "updraft/fleet/Script.h"
#include "updraft/fleet/TerminalGrant.h"
#include "updraft/fleet/Wake.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/manage/Limits.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/os_packages/PackageManagers.h"
#include "updraft/rule_lang/Packages.h"
#include "updraft/vm_hosts/DiskImage.h"
#include "updraft/vm_hosts/ProxmoxHost.h"
#include "updraft/vm_hosts/QemuHost.h"
#include "updraft/vm_hosts/VmHosts.h"
#include "Urls.h"
#include "Value.h"

#include <algorithm>

namespace updraft::agent
{

bool VmsReader::read()
{
    vm_hosts::VmSettings& vms = m_c.vms;
    vms.dir = m_c.stateDir + "/vms";

    if (!m_all.contains("vms"))
    {
        return true;
    }

    const base::Json& json = m_all["vms"];

    vms.enabled = Value::flag(json["enabled"], false);

    for (const std::string& h : Value::strings(json["hypervisors"]))
    {
        if (!fleet::Vms::knownHypervisor(h))
        {
            return fail("vms.hypervisors may list " + fleet::Vms::hypervisorList());
        }

        vms.hypervisors.push_back(h);
    }

    const std::string dir = Value::str(json["dir"], {});

    if (!dir.empty() && !base::Fs::isAbsolute(dir))
    {
        return fail("vms.dir must be an absolute path");
    }

    if (!dir.empty())
    {
        vms.dir = dir;
    }

    for (const auto& [name, t] : json["templates"].object())
    {
        if (!fleet::Vms::validName(name) || !t.isString() || t.asString().empty())
        {
            return fail("vms.templates maps names to a .vmx or .vhdx path, a VM's name or its Proxmox number");
        }

        vms.templates[name] = t.asString();
    }

    return vmImages(json["images"]) && vmNetworks(json["networks"]) && vmLimits(json) && proxmox(json["proxmox"]) &&
           pools(json);
}

bool VmsReader::pools(const base::Json& vms)
{
    std::string why;
    auto all = build_pool::PoolSettings::readAll(vms["pools"], &why);

    if (!all)
    {
        return fail("vms.pools: " + why);
    }

    if (!all->empty() && m_c.vms.proxmox.url.empty())
    {
        return fail("vms.pools needs vms.proxmox");
    }

    m_c.pools = std::move(*all);

    const base::Json& app = vms["github"];

    if (app.isNull())
    {
        return true;
    }

    const std::string id = Value::str(app["app"]);
    const std::string key = Value::str(app["key"]);

    if (!build_pool::GitHubApp::validId(id))
    {
        return fail("vms.github.app must be the client ID of a GitHub App");
    }

    if (why = build_pool::GitHubApp::keyProblem(key); !why.empty())
    {
        return fail("vms.github.key: " + why);
    }

    m_c.gitHubApp = { id, key };

    return true;
}

// An address with a host and a port, and nothing else.
bool VmsReader::serverOnly(const std::optional<base::Url>& url)
{
    return url && url->userInfo().empty() && !url->hasQuery() && !url->hasFragment() &&
           (url->path().empty() || url->path() == "/");
}

bool VmsReader::proxmox(const base::Json& o)
{
    vm_hosts::VmSettings& vms = m_c.vms;

    const bool used = std::ranges::find(vms.hypervisors, "proxmox") != vms.hypervisors.end();
    if (!o.isObject())
    {
        return !used || fail("vms.proxmox must say which server to use");
    }

    vm_hosts::VmSettings::Proxmox& proxmox = vms.proxmox;
    const auto url = base::Url::parse(Value::str(o["url"]));

    if (!serverOnly(url) || !(url->scheme() == "https" || Urls::loopbackHttp(*url)))
    {
        return fail("vms.proxmox.url must be https://<host>:8006 and nothing more");
    }

    proxmox.url = url->toString();

    if (proxmox.url.ends_with('/'))
    {
        proxmox.url.pop_back();
    }

    if (const std::string page = Value::str(o["page"]); !page.empty())
    {
        const auto at = base::Url::parse(page);
        if (!serverOnly(at) || at->scheme() != "https")
        {
            return fail("vms.proxmox.page must be https://<host>:8006 and nothing more");
        }

        proxmox.page = page.ends_with('/') ? page.substr(0, page.size() - 1) : page;
    }

    proxmox.node = Value::str(o["node"]);
    proxmox.storage = Value::str(o["storage"]);
    proxmox.pool = Value::str(o["pool"]);
    proxmox.caFile = Value::str(o["ca_file"]);
    proxmox.token = Value::str(o["token"]);

    if (!vm_hosts::ProxmoxApi::validId(proxmox.node) || !vm_hosts::ProxmoxApi::validId(proxmox.storage))
    {
        return fail("vms.proxmox needs the names of a node and a storage");
    }

    if (!proxmox.pool.empty() && !vm_hosts::ProxmoxApi::validId(proxmox.pool))
    {
        return fail("vms.proxmox.pool must be a pool's name");
    }

    if (!proxmox.caFile.empty() && !base::Fs::isAbsolute(proxmox.caFile))
    {
        return fail("vms.proxmox.ca_file must be an absolute path");
    }

    return vm_hosts::ProxmoxApi::validToken(proxmox.token) || fail("vms.proxmox.token must be user@realm!name=secret");
}

bool VmsReader::vmImages(const base::Json& o)
{
    for (const auto& [name, i] : o.object())
    {
        vm_hosts::VmSettings::Image image
        {
            Value::str(i["file"], {}),
            Value::str(i["format"], {}),
            Value::str(i["seed"], {}),
            Value::str(i["proxmox"], {})
        };

        const std::string at = "vms.images." + name;

        if (!fleet::Vms::validName(name))
        {
            return fail("vms.images names must be lower-case words");
        }

        if (image.file.empty() && image.proxmox.empty())
        {
            return fail(at + " needs a file, or proxmox");
        }

        if ((!image.file.empty() && !base::Fs::isAbsolute(image.file)) ||
            (!image.seed.empty() && !base::Fs::isAbsolute(image.seed)))
        {
            return fail(at + ".file and .seed must be absolute paths");
        }

        if (image.format.empty())
        {
            image.format = vm_hosts::DiskImage::formatOf(image.file);
        }

        if (!image.file.empty() && !vm_hosts::DiskImage::knownFormat(image.format))
        {
            return fail(at + ".format must say qcow2, raw, vmdk or vhdx");
        }

        if (!image.proxmox.empty() && !vm_hosts::ProxmoxHost::validImage(image.proxmox))
        {
            return fail(at + ".proxmox must be <storage>:import/<file>, a .qcow2, .raw or .vmdk");
        }

        m_c.vms.images[name] = image;
    }

    return true;
}

bool VmsReader::vmNetworks(const base::Json& o)
{
    for (const auto& [name, n] : o.object())
    {
        if (!fleet::Vms::validName(name))
        {
            return fail("vms.networks names must be lower-case words");
        }

        vm_hosts::VmSettings::Network& network = m_c.vms.networks[name];
        for (const vm_hosts::VmHostKind& kind : vm_hosts::VmHosts::all())
        {
            const std::string place = Value::str(n[kind.name], {});

            if (!place.empty() && !kind.validNetwork(place))
            {
                return fail("vms.networks." + name + "." + kind.name + " must be " + kind.networks);
            }

            network.places[kind.name] = place;
        }
    }

    return true;
}

bool VmsReader::vmLimits(const base::Json& o)
{
    vm_hosts::VmSettings& vms = m_c.vms;
    vms.maxVms = Value::whole(o["max_vms"], vms.maxVms);
    vms.maxMemoryMib = Value::whole(o["max_memory_mib"], vms.maxMemoryMib);
    vms.maxDiskGib = Value::whole(o["max_disk_gib"], vms.maxDiskGib);
    vms.maxCpus = Value::whole(o["max_cpus"], vms.maxCpus);

    if (vms.maxVms < 1 || vms.maxVms > 64 || vms.maxMemoryMib < 512 || vms.maxDiskGib < 4 || vms.maxCpus < 1)
    {
        return fail(
            "vms limits: max_vms 1 to 64, max_memory_mib at least 512, max_disk_gib at least 4, max_cpus at least 1");
    }

    vms.pictures = Value::flag(o["pictures"], vms.pictures);
    vms.copyAny = Value::flag(o["copy_any"], vms.copyAny);
    vms.manageOthers = Value::flag(o["manage_others"], vms.manageOthers);
    vms.maxSnapshots = Value::whole(o["max_snapshots"], vms.maxSnapshots);
    vms.maxSnapshotGib = Value::whole(o["max_snapshot_gib"], vms.maxSnapshotGib);

    if (vms.maxSnapshots < 0 || vms.maxSnapshots > 16 || vms.maxSnapshotGib < 1)
    {
        return fail("vms limits: max_snapshots 0 to 16, max_snapshot_gib at least 1");
    }

    vms.vmcli = Value::str(o["vmcli"], vms.vmcli);
    vms.vmrun = Value::str(o["vmrun"], vms.vmrun);

    if (!base::Fs::isAbsolute(vms.vmcli) || !base::Fs::isAbsolute(vms.vmrun))
    {
        return fail("vms.vmcli and vms.vmrun must be absolute paths");
    }

    vms.virsh = Value::str(o["virsh"], vms.virsh);
    vms.qemuImg = Value::str(o["qemu_img"], vm_hosts::DiskImage::defaultTool());
    vms.powershell = Value::str(o["powershell"], vms.powershell);

    if (!base::Fs::isAbsolute(vms.virsh) || !base::Fs::isAbsolute(vms.qemuImg))
    {
        return fail("vms.virsh and vms.qemu_img must be absolute paths");
    }

    if (!vms.powershell.empty() && !base::Fs::isAbsolute(vms.powershell))
    {
        return fail("vms.powershell must be an absolute path");
    }

    vms.tart = Value::str(o["tart"], vms.tart);
    vms.vboxmanage = Value::str(o["vboxmanage"], vms.vboxmanage);
    vms.qemu = Value::str(o["qemu"], vm_hosts::QemuHost::defaultFolder());

    if (!base::Fs::isAbsolute(vms.qemu))
    {
        return fail("vms.qemu must be an absolute path");
    }

    if (!base::Fs::isAbsolute(vms.tart) || (!vms.vboxmanage.empty() && !base::Fs::isAbsolute(vms.vboxmanage)))
    {
        return fail("vms.tart and vms.vboxmanage must be absolute paths");
    }

    return true;
}

} // namespace updraft::agent
