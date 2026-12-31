#include "RegistryCommands.h"

#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"

#include <cstdint>
#include <optional>
#include <utility>

namespace updraft::legacy
{

using base::Text;

CommandGroup::Commands RegistryCommands::commands()
{
    return
    {
        { "WriteRegStr", { by(this, &RegistryCommands::writeText) } },
        { "WriteRegExpandStr", { by(this, &RegistryCommands::writeExpand) } },
        { "WriteRegDWORD", { by(this, &RegistryCommands::writeDword) } },
        { "WriteRegQWORD", { by(this, &RegistryCommands::writeQword) } },
        { "ReadRegStr", { by(this, &RegistryCommands::readReg), { 0 } } },
        { "DeleteRegValue", { by(this, &RegistryCommands::deleteValue) } },
        { "DeleteRegKey", { by(this, &RegistryCommands::deleteKey) } },
        { "AddUninstallEntry", { by(this, &RegistryCommands::uninstallEntry), {}, 4 } },
    };
}

std::string RegistryCommands::writeText(const ScriptCall& c)
{
    return m_registry.write(Registry::key(c.a[0], c.a[1]), c.a[2],
                            RegValue::text(Charset::fromUtf8(m_state.nativePaths(c.a[3]), m_ground.host.charset())));
}

std::string RegistryCommands::writeExpand(const ScriptCall& c)
{
    return m_registry.write(
        Registry::key(c.a[0], c.a[1]), c.a[2],
        RegValue::text(Charset::fromUtf8(m_state.nativePaths(c.a[3]), m_ground.host.charset()), true));
}

std::string RegistryCommands::number(const ScriptCall& c, std::uint64_t max, bool wide)
{
    std::uint64_t n = 0;

    if (!Text::toUInt64(c.a[3], &n) || n > max)
    {
        return "'" + c.a[3] + "' is no number that fits";
    }

    return m_registry.write(Registry::key(c.a[0], c.a[1]), c.a[2], RegValue::number(n, wide));
}

std::string RegistryCommands::writeDword(const ScriptCall& c)
{
    return number(c, 0xffffffffu, false);
}

std::string RegistryCommands::writeQword(const ScriptCall& c)
{
    return number(c, ~std::uint64_t(0), true);
}

std::string RegistryCommands::readReg(const ScriptCall& c)
{
    const Registry* registry = m_ground.computer.registry();
    const std::string key = Registry::key(c.a[1], c.a[2]);

    if (!registry || key.empty())
    {
        return "that is no registry key";
    }

    const auto readRegistry = registry->read(key, c.a[3]);

    m_state.result(c.a[0], readRegistry ? std::optional<std::string>(
                                              Charset::toUtf8(readRegistry->shown(), m_ground.host.charset()))
                                        : std::nullopt);
    return {};
}

std::string RegistryCommands::uninstallEntry(const ScriptCall& c)
{
    if (!m_ground.computer.registry())
    {
        return {}; // a Mac has no list of programs
    }

    const std::string key = std::string(c.has("machine") ? "HKLM" : "HKCU") +
                            "\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + c.a[0];

    const auto put = [&](const char* name, const std::string& text)
    {
        return m_registry.write(key, name,
                                RegValue::text(Charset::fromUtf8(m_state.nativePaths(text), m_ground.host.charset())));
    };

    const std::pair<const char*, std::string> all[] =
    {
        {
            "DisplayName",
            c.a[1]
        },
        {
            "DisplayVersion",
            c.a[2]
        },
        {
            "Publisher",
            c.a[3]
        },
        {
            "UninstallString",
            uds::Strings::windowsCommand(c.a[4])
        },
        {
            "InstallLocation",
            m_state.var("OUTDIR")
        }
    };

    for (const auto& [name, text] : all)
    {
        if (const std::string why = put(name, text); !why.empty())
        {
            return why;
        }
    }

    return c.flag("icon").empty() ? std::string() : put("DisplayIcon", m_state.path(c.flag("icon")));
}

std::string RegistryCommands::deleteValue(const ScriptCall& c)
{
    return m_registry.removeValue(Registry::key(c.a[0], c.a[1]), c.a[2]);
}

std::string RegistryCommands::deleteKey(const ScriptCall& c)
{
    return m_registry.removeKey(Registry::key(c.a[0], c.a[1]));
}

} // namespace updraft::legacy
