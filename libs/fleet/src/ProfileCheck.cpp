#include "ProfileCheck.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/fleet/FileRef.h"
#include "updraft/fleet/Netboot.h"

#include <set>

namespace updraft::fleet
{

FieldProblems ProfileCheck::run()
{
    need(Netboot::validMac(m_p.mac), "mac", "must be lower-case aa:bb:cc:dd:ee:ff");

    if (Netboot::validMac(m_p.mac))
    {
        need(unicast(m_p.mac), "mac", "must be a network card's own (unicast) address");
    }

    need(Netboot::validHostname(m_p.hostname), "hostname", "must be one lower-case DNS label: letters, digits and -");

    for (const auto& slot : Netboot::files(m_p.kind))
    {
        file(slot);
    }

    if (m_p.windows())
    {
        drivers();
    }
    else
    {
        need(Netboot::validCmdline(m_p.cmdline), "cmdline",
             "must be plain printable text without quotes, $, ;, |, &, # or backslashes, 512 characters at most");
    }

    const bool text = m_p.config.find('\0') == std::string::npos && base::Text::sanitizeUtf8(m_p.config) == m_p.config;

    need(!m_p.config.empty() && text, "config", "must be the installer's answer file, as UTF-8 text");
    return std::move(m_out);
}

void ProfileCheck::file(const Netboot::FileSlot& slot)
{
    const FileRef& file = m_p.*slot.file;
    const std::string key = slot.key;

    if (file.empty() && !slot.needed)
    {
        return;
    }

    if (key == "agent")
    {
        need(Netboot::agentPackage(file.name, m_p.kind), "agent.name", agentText());
    }
    else if (key == "tools")
    {
        need(Fetch::validName(file.name) && file.name.ends_with(".zip"), "tools.name",
             "must name a .zip of guest tools");
    }
    else
    {
        need(Fetch::validName(file.name), key + ".name",
             file.name.empty()
                 ? "must name a file: " + needs()
                 : "must be a bare file name: letters, digits, \".\", \"_\", \"+\" or \"-\", not starting with a dot");
    }

    sha(key, file);
}

std::string ProfileCheck::needs() const
{
    if (m_p.windows())
    {
        return "windows needs bcd, boot_sdi and boot_wim";
    }

    const std::string kind = Netboot::kindName(m_p.kind);

    return kind + (m_p.needsIso() ? " needs the iso, its kernel and initrd" : " needs a kernel and initrd");
}

void ProfileCheck::drivers()
{
    need(m_p.drivers.size() <= Netboot::kMaxDrivers, "drivers", "must list at most 64 files");

    std::set<std::string> names;
    for (std::size_t i = 0; i < m_p.drivers.size(); ++i)
    {
        const FileRef& file = m_p.drivers[i];
        const std::string key = "drivers." + std::to_string(i);

        need(Netboot::driverFile(file.name), key + ".name", "must list driver files: .inf, .sys, .cat, .dll or .exe");
        need(names.insert(base::Text::lower(file.name)).second, key + ".name", "must list no file twice");
        sha(key, file);
    }
}

} // namespace updraft::fleet
