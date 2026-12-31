#include "updraft/agent/MachineCopy.h"

#include "updraft/agent/CentralSettings.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/GuestProbe.h"

#include <algorithm>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace updraft::agent
{

using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;

std::string MachineCopy::hashed(std::string_view uuid)
{
    std::string hex;

    for (const char c : Text::lower(std::string(uuid)))
    {
        if (c == '-')
        {
            continue;
        }

        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
        {
            return {};
        }

        hex += c;
    }

    static const std::string kCommon = "03000200040005000006000700080009"; // what some makers leave in every board
    if (hex.size() != 32 || hex == kCommon || hex.find_first_not_of(hex[0]) == std::string::npos)
    {
        return {};
    }

    return Crypto::sha256Hex("updraft hardware " + hex).substr(0, 32);
}

// In a container the files are those of the computer it runs on, which may change under it.
std::string MachineCopy::fromRoot(const std::string& root)
{
    for (const char* mark : { "/.dockerenv", "/run/.containerenv", "/run/systemd/container" })
    {
        if (Fs::existsAny(root + mark))
        {
            return {};
        }
    }

    const std::string hypervisor = GuestProbe::fromRoot(root).hypervisor;
    if (hypervisor == "none" || hypervisor == "unknown")
    {
        return {};
    }

    return hashed(Text::trimmed(Fs::readFile(root + "/sys/class/dmi/id/product_uuid", 256).value_or("")));
}

// Each structure: type, length, two bytes of handle, its fields, then strings up to two zero bytes. Type 1 has the UUID
// at 8.
std::string MachineCopy::fromSmbios(std::string_view t)
{
    constexpr std::size_t kUuidAt = 8;
    constexpr std::size_t kUuid = 16;
    while (t.size() >= 4)
    {
        const std::size_t length = static_cast<unsigned char>(t[1]);

        if (length < 4 || length > t.size())
        {
            return {};
        }

        if (t[0] == 1)
        {
            return length < kUuidAt + kUuid ? std::string() : Crypto::toHex(std::string(t.substr(kUuidAt, kUuid)));
        }

        const std::size_t end = t.find(std::string_view("\0\0", 2), length);

        if (end == std::string_view::npos)
        {
            return {};
        }

        t.remove_prefix(end + 2);
    }

    return {};
}

std::string MachineCopy::hardware()
{
#if defined(__linux__)
    return fromRoot("");
#elif defined(_WIN32)
    const std::string hypervisor = GuestProbe::probe().hypervisor;
    if (hypervisor == "none" || hypervisor == "unknown")
    {
        return {};
    }

    constexpr DWORD kRaw = 'RSMB';
    constexpr DWORD kHeader = 8;
    constexpr DWORD kMost = 1 << 20;
    const DWORD size = GetSystemFirmwareTable(kRaw, 0, nullptr, 0);

    if (size <= kHeader || size > kMost)
    {
        return {};
    }

    std::string table(size, '\0');

    if (GetSystemFirmwareTable(kRaw, 0, table.data(), size) != size)
    {
        return {};
    }

    return hashed(fromSmbios(std::string_view(table).substr(kHeader)));
#else
    return {};
#endif
}

Json MachineCopy::read(const std::string& stateDir)
{
    const Json parsed = Json::parse(Fs::readFile(stateDir + kFile, 4096).value_or("")).value_or(Json());

    return parsed["format"].integer() == 1 ? parsed : Json();
}

bool MachineCopy::write(const std::string& stateDir, const Json& record)
{
    return Fs::writeFileAtomic(stateDir + kFile, record.dump(1) + "\n", Fs::Access::Private);
}

// The one it took as a copy, also when the system has been given a new one since; but an owner who names another wins.
std::string MachineCopy::idOf(const AgentConfig& config, const Json& record)
{
    const std::string own = config.machineId.empty() ? base::Platform::machineId() : config.machineId;
    const std::string taken = record["machine"].asString();
    const bool named = own != base::Platform::machineId() && own != record["from"].asString();

    return taken.empty() || named ? own : taken;
}

void MachineCopy::settle(AgentConfig* config, bool starting, const Log& log, const std::string& hardware)
{
    const Json record = read(config->stateDir);
    const std::string before = record["hardware"].asString();
    const std::string had = idOf(*config, record);

    if (hardware.empty() || before.empty() || before == hardware)
    {
        config->machineId = had;
        return;
    }

    const std::string from = config->machineId.empty() ? base::Platform::machineId() : config->machineId;

    config->machineId = Crypto::sha256Hex(had + "|" + hardware).substr(0, 32);

    if (!starting)
    {
        return;
    }

    // The files first: when this is cut short, it is a copy once more at the next start.
    for (const char* file : { MachineIdentity::kFile, CentralSettings::kFile })
    {
        Fs::remove(config->stateDir + file);
    }

    if (!write(config->stateDir, Json()
                                     .set("format", 1)
                                     .set("hardware", hardware)
                                     .set("machine", config->machineId)
                                     .set("from", from)
                                     .set("copy", true)
                                     .set("old_work", true)))
    {
        log("error", "cannot write " + config->stateDir + kFile);
    }

    log("warn",
        "this virtual machine is a copy of another (its hardware UUID is new), so it is a new machine and has to join its fleet by itself: updraftd enroll");
}

void MachineCopy::remember(const AgentConfig& config, const std::string& hardware)
{
    if (!hardware.empty() && read(config.stateDir)["hardware"].asString().empty())
    {
        write(config.stateDir, Json().set("format", 1).set("hardware", hardware));
    }
}

bool MachineCopy::hasOldWork(const std::string& stateDir)
{
    return read(stateDir)["old_work"].asBool();
}

bool MachineCopy::isCopy(const std::string& stateDir)
{
    return read(stateDir)["copy"].asBool();
}

void MachineCopy::oldWorkGone(const std::string& stateDir)
{
    if (Json record = read(stateDir); record["old_work"].asBool())
    {
        write(stateDir, record.set("old_work", false));
    }
}

} // namespace updraft::agent
