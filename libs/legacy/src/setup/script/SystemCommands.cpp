#include "SystemCommands.h"

#include <cstdint>
#include <optional>

namespace updraft::legacy
{

CommandGroup::Commands SystemCommands::commands()
{
    return
    {
        { "ReadEnvStr", { by(this, &SystemCommands::readEnv), { 0 } } },
        { "RebootRequired", { by(this, &SystemCommands::rebootRequired) } },
        { "CheckDiskSpace", { by(this, &SystemCommands::diskSpace), { 0 } } },
        { "OSVersion", { by(this, &SystemCommands::osVersion), { 0 } } },
        { "IsUserAdmin", { by(this, &SystemCommands::isAdmin), { 0 } } },
    };
}

std::string SystemCommands::readEnv(const ScriptCall& c)
{
    const auto variable = m_ground.computer.variable(c.a[1]);

    m_state.result(c.a[0], variable ? std::optional<std::string>(Charset::toUtf8(*variable, m_ground.host.charset()))
                                    : std::nullopt);
    return {};
}

std::string SystemCommands::rebootRequired(const ScriptCall&)
{
    m_state.set("REBOOT_REQUIRED", "1");
    return {};
}

std::string SystemCommands::osVersion(const ScriptCall& c)
{
    m_state.set(c.a[0], m_ground.computer.systemVersion());
    return {};
}

std::string SystemCommands::isAdmin(const ScriptCall& c)
{
    m_state.set(c.a[0], m_ground.computer.administrator() ? "1" : "0");
    return {};
}

std::string SystemCommands::diskSpace(const ScriptCall& c)
{
    const std::int64_t free = m_ground.computer.freeBytes(m_ground.native(m_state.path(c.a[1])));

    if (free < 0)
    {
        return "cannot tell how much is free on " + c.a[1];
    }

    m_state.set(c.a[0], std::to_string(free / (1024 * 1024)));
    return {};
}

} // namespace updraft::legacy
