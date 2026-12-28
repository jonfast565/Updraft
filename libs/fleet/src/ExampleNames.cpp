#include "ExampleNames.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/BootProfile.h"
#include "updraft/fleet/GuestTools.h"

namespace updraft::fleet
{

using base::Json;

// arm64 starters name arm64 files and mirrors: "debian-13-linux" becomes "debian-13-arm64-linux", x86_64 aarch64.
std::string ExampleNames::forArch(const std::string& text, bool arm, bool fileName)
{
    if (!arm)
    {
        return text;
    }

    if (!fileName)
    {
        return base::Text::replaceAll(text, "x86_64", "aarch64");
    }

    if (text.find("amd64") != std::string::npos)
    {
        return base::Text::replaceAll(text, "amd64", "arm64");
    }

    const std::size_t dash = text.find_last_of('-');

    return dash == std::string::npos ? text + "-arm64" : text.substr(0, dash) + "-arm64" + text.substr(dash);
}

// WinPE's files from the ISO, the network driver for the hypervisor's card (virtio-win's NetKVM, VMware's vmxnet3) and
// a .zip of its guest tools.
Json ExampleNames::windowsProfile(bool arm, BootProfile::Hypervisor hv)
{
    const std::string fill(64, '0');

    const auto file = [&](const std::string& name)
    {
        return Json().set("name", forArch(name, arm, true)).set("sha256", fill);
    };

    Json json;

    json.set("kind", "windows")
        .set("bcd", file("win11-24h2-amd64-bcd"))
        .set("boot_sdi", file("win11-24h2-amd64-boot.sdi"))
        .set("boot_wim", file("win11-24h2-amd64-boot.wim"));

    std::vector<std::string> drivers;

    if (hv == BootProfile::Hypervisor::Qemu)
    {
        drivers = { "netkvm.inf", "netkvm.sys", "netkvm.cat", "netkvmco.exe", "netkvmp.exe" };
    }

    if (hv == BootProfile::Hypervisor::Vmware)
    {
        drivers = { "vmxnet3.inf", "vmxnet3.sys", "vmxnet3.cat" };
    }

    Json list = Json::Array{};

    for (const std::string& d : drivers)
    {
        list.push(Json().set("name", d).set("sha256", fill));
    }

    if (!drivers.empty())
    {
        json.set("drivers", std::move(list));
    }

    if (hv != BootProfile::Hypervisor::None)
    {
        json.set("tools", file("updraft-tools-" + GuestTools::hypervisorName(hv) + ".zip"));
    }

    return json;
}

} // namespace updraft::fleet
