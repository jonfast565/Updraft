#include "updraft/vm_hosts/TartHost.h"

#include "updraft/base/Arch.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/vm_hosts/VmFolder.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <system_error>

namespace updraft::vm_hosts
{

using base::Fs;
using base::Json;
using base::Text;

namespace
{

const char* const kBootImage = "updraft-boot.img";
const char* const kSettings = "updraft-run.json";
const char* const kLog = "updraft-run.log";
const char* const kNotOurs = "Tart's VM of that name is not the one this agent made";

constexpr int kPollMs = 500;
constexpr int kStartPolls = 30; // 15 s for `tart run` to take the VM
constexpr int kSteadyPolls = 6; // and 3 s in which it must not give up again

} // namespace

bool TartHost::validNetwork(std::string_view network)
{
    if (network == "shared" || network == "host")
    {
        return true;
    }

    if (!network.starts_with("bridged:"))
    {
        return false;
    }

    const std::string_view name = network.substr(8);

    // "list" makes Tart print the interfaces instead of running the VM
    const auto matches = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    };

    return !name.empty() && name.size() <= 15 && name != "list" && std::ranges::all_of(name, matches);
}

std::string TartHost::defaultHome()
{
    std::string home;
    if (base::Platform::envVar("TART_HOME", &home) && Fs::isAbsolute(home))
    {
        return home;
    }

    return Fs::utf8(Fs::path(base::Platform::homeDir()) / ".tart");
}

VmHost::Variables TartHost::variables(const std::string& home)
{
    return { { "TART_HOME", home }, { "TART_NO_AUTO_PRUNE", "1" } };
}

TartHost::Launch TartHost::processLaunch(const std::string& home)
{
    return [home](const std::string& program, const std::vector<std::string>& args, const std::string& log)
    {
        base::Environment env = base::Environment::system();

        for (const auto& [name, value] : variables(home))
        {
            env.insert(name, value);
        }

        std::string why;

        return base::Process::startDetached(program, args, {}, env, log, &why) ? std::string() : why;
    };
}

int TartHost::diskGb(int gib)
{
    constexpr std::int64_t kGb = 1000 * 1000 * 1000;

    return int((std::int64_t(gib) * 1024 * 1024 * 1024 + kGb - 1) / kGb);
}

// The guest's clipboard and sound stay its own. The boot disk is read-only: an installer cannot take it for its target.
std::vector<std::string> TartHost::runArgs(const std::string& name, const std::string& network,
                                           const std::string& bootDisk)
{
    std::vector<std::string> list{ "run", name, "--no-graphics", "--no-audio", "--no-clipboard" };

    if (network == "host")
    {
        list.push_back("--net-host");
    }

    if (network.starts_with("bridged:"))
    {
        list.push_back("--net-bridged=" + network.substr(8));
    }

    if (!bootDisk.empty())
    {
        list.push_back("--disk=" + bootDisk + ":ro");
    }

    return list;
}

std::string TartHost::folder(const std::string& name) const
{
    return Fs::utf8(Fs::path(m_home) / "vms" / name);
}

// The id is "<name>:<mark>".
std::string TartHost::ownedName(const std::string& id) const
{
    const std::size_t colon = id.find(':');
    const std::string name = id.substr(0, colon);

    if (colon == std::string::npos || !fleet::Vms::validName(name))
    {
        return {};
    }

    return VmFolder::owns(folder(name), id.substr(colon + 1)) ? name : std::string();
}

// Tart's words go to the fleet server: without the owner's folders in them.
std::string TartHost::withoutPaths(std::string said) const
{
    said = Text::replaceAll(said, m_home, "Tart's folder");

    const std::string home = base::Platform::homeDir();

    return home.size() > 1 ? Text::replaceAll(said, home, "~") : said;
}

std::string TartHost::failed(const std::string& what, const base::Process::Outcome& o) const
{
    return withoutPaths(failure(what, o));
}

std::optional<std::vector<TartHost::Machine>> TartHost::list(std::string* why)
{
    const auto result = m_exec(m_tart, { "list", "--source", "local", "--format", "json" });
    const auto doc = result.ok() ? Json::parse(result.output) : std::nullopt;

    if (!doc || !doc->isArray())
    {
        *why = result.ok() ? "tart list: its answer could not be read" : failed("tart list", result);

        return std::nullopt;
    }

    std::vector<Machine> all;

    for (const Json& e : doc->array())
    {
        all.push_back({ e["Name"].asString(), e["State"].asString(), {} });
    }

    return all;
}

std::optional<TartHost::Machine> TartHost::get(const std::string& name)
{
    const auto result = m_exec(m_tart, { "get", name, "--format", "json" });
    const auto doc = result.ok() ? Json::parse(result.output) : std::nullopt;

    if (!doc || !doc->isObject())
    {
        return std::nullopt;
    }

    return Machine
    {
        name,
        (*doc)["State"].asString(),
        Text::lower((*doc)["MACAddress"].asString())
    };
}

std::string TartHost::sourceName(const VmCreate& c) const
{
    return c.sourceId.empty() ? c.templateRef : ownedName(c.sourceId);
}

// Only a VM that is there and off: Tart would fetch an unknown name from a registry, and copy a suspended VM's memory.
std::string TartHost::sourceProblem(const VmCreate& c, const std::vector<Machine>& all) const
{
    if (c.entry.spec)
    {
        return {};
    }

    const std::string original = sourceName(c);

    const auto hasName = [&](const Machine& m)
    {
        return m.name == original;
    };

    const auto source = std::ranges::find_if(all, hasName);

    if (!c.sourceId.empty() && original.empty())
    {
        return kNotOurs;
    }

    if (source == all.end() || original.starts_with("-"))
    {
        return "Tart has no local VM of the original's name";
    }

    return source->state == "stopped" ? "" : "the original must be stopped";
}

VmCreated TartHost::create(const VmCreate& c)
{
    const std::string& name = c.entry.name;
    std::string why;
    const auto all = list(&why);

    if (!all)
    {
        return { {}, {}, "tool", why };
    }

    const auto hasName = [&](const Machine& m)
    {
        return m.name == name;
    };

    if (Fs::existsAny(folder(name)) || std::ranges::any_of(*all, hasName))
    {
        return { {}, {}, "exists", "Tart already has a VM called " + name };
    }

    if (why = sourceProblem(c, *all); !why.empty())
    {
        return { {}, {}, "tool", why };
    }

    // Commands name a template (fleet::Vms); an empty VM is for the test with a real Tart.
    // Tart makes a VM aside and moves it to its place, so one that failed leaves none.
    const auto result = c.entry.spec ? m_exec(m_tart,
    {
        "create", name, "--linux", "--disk-size", std::to_string(diskGb(c.entry.spec->diskGib))
    })
                                     : m_exec(m_tart, { "clone", sourceName(c), name });
    if (!result.ok())
    {
        return { {}, {}, "tool", failed(c.entry.spec ? "tart create" : "tart clone", result) };
    }

    const std::string mark = base::Crypto::toHex(base::Crypto::randomBytes(16));
    const std::string id = name + ":" + mark;

    if (!VmFolder::mark(folder(name), mark))
    {
        (void)m_exec(m_tart, { "delete", name });
        return { {}, {}, "tool", "cannot write into the new VM's folder" };
    }

    if (why = configure(c, name); !why.empty())
    {
        return { id, {}, "tool", why };
    }

    const auto made = get(name);

    return { id, made ? made->mac : std::string(), {}, {} };
}

std::string TartHost::configure(const VmCreate& c, const std::string& name)
{
    std::vector<std::string> list{ "set", name, "--mac", c.entry.mac };

    if (c.entry.spec)
    {
        list.insert(list.end(),
        {
            "--cpu", std::to_string(c.entry.spec->cpus), "--memory", std::to_string(c.entry.spec->memoryMib)
        });
    }
    else if (base::Platform::currentArch() == base::Arch::Arm64)
    {
        list.push_back("--random-serial"); // a cloned Mac is a machine of its own
    }

    const auto result = m_exec(m_tart, list);
    if (!result.ok())
    {
        return failed("tart set", result);
    }

    if (!c.bootDisk.empty())
    {
        std::error_code ec;

        std::filesystem::copy_file(Fs::path(c.bootDisk), Fs::path(folder(name)) / kBootImage, ec);

        if (ec)
        {
            return "cannot copy the boot disk into the VM's folder: " + ec.message();
        }
    }

    Json settings;

    settings.set("network", c.network.on("tart")).set("mac", c.entry.mac).set("boot_disk", !c.bootDisk.empty());
    return Fs::writeFileAtomic(VmFolder::file(folder(name), kSettings), settings.dump())
               ? ""
               : "cannot write into the new VM's folder";
}

std::optional<TartHost::Settings> TartHost::settingsFrom(const std::string& json)
{
    const auto parsed = Json::parse(json);

    if (!parsed || !parsed->isObject() || !validNetwork((*parsed)["network"].asString()))
    {
        return std::nullopt;
    }

    return Settings
    {
        (*parsed)["network"].asString(),
        (*parsed)["mac"].asString(),
        (*parsed)["boot_disk"].asBool(false)
    };
}

std::string TartHost::start(const std::string& id)
{
    const std::string name = ownedName(id);

    if (name.empty())
    {
        return kNotOurs;
    }

    if (power(id) == VmPower::Running)
    {
        return {};
    }

    const auto settings = settingsFrom(Fs::readFile(VmFolder::file(folder(name), kSettings), 1 << 16).value_or(""));

    if (!settings)
    {
        return "the VM's network settings could not be read";
    }

    const std::string log = VmFolder::file(folder(name), kLog);

    const std::string boot = settings->bootDisk ? VmFolder::file(folder(name), kBootImage) : std::string();
    if (const std::string why = m_launch(m_tart, runArgs(name, settings->network, boot), log); !why.empty())
    {
        return withoutPaths("tart run: " + why);
    }

    return waitUntilRunning(name, *settings, log);
}

// Tart calls a VM running once it holds the VM's lock, a moment before the VM really starts, which can still fail
// (macOS allows only so many Macs at once). So it has to stay running, and the MAC has to be the one the VM was made
// with: Tart gives a VM another one when a running VM has the same.
std::string TartHost::waitUntilRunning(const std::string& name, const Settings& s, const std::string& log)
{
    int steady = 0;

    for (int polls = 0; polls < kStartPolls && steady < kSteadyPolls; ++polls)
    {
        m_pause(kPollMs);

        const auto now = get(name);
        const bool running = now && now->state == "running";

        if (running && now->mac != s.mac)
        {
            return "it runs, but Tart gave it another MAC: a running VM has the same one";
        }

        if (!running && steady > 0)
        {
            break;
        }

        steady += running ? 1 : 0;
    }

    if (steady >= kSteadyPolls)
    {
        return {};
    }

    const std::string said = Text::trimmed(Fs::readPrefix(log, 1 << 16).value_or(""));
    const std::string last = said.substr(said.find_last_of('\n') + 1);

    return "tart run: the VM did not stay running" +
           (last.empty() ? "" : " (" + Text::leftUtf16(withoutPaths(last), 300) + ")");
}

std::string TartHost::stop(const std::string& id)
{
    const std::string name = ownedName(id);

    if (name.empty())
    {
        return kNotOurs;
    }

    const auto result = m_exec(m_tart, { "stop", name });

    return result.ok() ? std::string() : failed("tart stop", result);
}

// `tart suspend` ends a VM that was not started for it, losing what it was doing; one that was has no source of random
// numbers, which an installer wants. So the agent's VMs are not started for it.
std::string TartHost::suspend(const std::string&)
{
    return "Tart cannot suspend this VM without losing its work; stop it instead";
}

std::string TartHost::remove(const std::string& id)
{
    const std::string name = ownedName(id);

    if (name.empty())
    {
        return kNotOurs;
    }

    const VmPower now = power(id);

    if (now == VmPower::Unknown)
    {
        return "Tart did not say what the VM is doing, so it was not deleted";
    }

    if (now == VmPower::Running)
    {
        if (const std::string why = stop(id); !why.empty())
        {
            return why;
        }
    }

    const auto result = m_exec(m_tart, { "delete", name }); // its folder goes with it

    return result.ok() ? std::string() : failed("tart delete", result);
}

// Tart counts in units of 1000^3 bytes. Its copy shares the disk's blocks until one of the two changes them, so what
// the files take is the most a copy needs.
VmSource TartHost::source(const std::string& id)
{
    const std::string name = ownedName(id);

    return name.empty() ? VmSource{} : sizeOf(name);
}

VmSource TartHost::sizeOf(const std::string& name)
{
    const auto result = m_exec(m_tart, { "get", name, "--format", "json" });
    const auto doc = result.ok() ? Json::parse(result.output) : std::nullopt;

    if (!doc)
    {
        return {};
    }

    constexpr std::int64_t gb = 1000 * 1000 * 1000;
    const std::int64_t disk = (*doc)["Disk"].integer().value_or(0);
    const std::string size = (*doc)["Size"].asString(); // "3.214"; counted up to the next whole one
    std::int64_t whole = 0;
    const bool said = Text::toInt64(size.substr(0, size.find('.')), &whole) && whole >= 0 && whole < 1000000;

    return { disk > 0 && disk < 1000000 ? disk * gb : -1, said ? (whole + 1) * gb : -1, Fs::freeBytes(folder(name)) };
}

std::optional<std::vector<VmOther>> TartHost::others(std::string* why)
{
    const auto all = list(why);

    if (!all)
    {
        return std::nullopt;
    }

    std::vector<VmOther> out;

    for (const Machine& m : *all)
    {
        out.push_back(
        {
            m.name,
            m.name,
            {},
            m.state == "stopped"     ? VmPower::Stopped
            : m.state == "running"   ? VmPower::Running
            : m.state == "suspended" ? VmPower::Suspended
                                     : VmPower::Unknown,
            sizeOf(m.name)
        });
    }

    return out;
}

VmPower TartHost::power(const std::string& id)
{
    const std::string name = ownedName(id);
    const auto now = name.empty() ? std::nullopt : get(name);

    if (!now)
    {
        return VmPower::Unknown;
    }

    if (now->state == "running")
    {
        return VmPower::Running;
    }

    if (now->state == "suspended")
    {
        return VmPower::Suspended;
    }

    return now->state == "stopped" ? VmPower::Stopped : VmPower::Unknown;
}

std::shared_ptr<VmHost> TartHost::real(const VmSettings& settings, const std::function<bool()>&)
{
    const std::string home = defaultHome();

    return std::make_shared<TartHost>(settings.tart, home, processExec(5 * 60 * 1000, {}, false, variables(home)),
                                      processLaunch(home));
}

} // namespace updraft::vm_hosts
