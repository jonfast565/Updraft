#include "updraft/machine_facts/LinuxUpdates.h"

#include "Timers.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/IniText.h"

namespace updraft::agent
{

using base::Json;
using base::Text;
using Is = SystemState::Is;

namespace
{

constexpr const char* kApt = "/etc/apt/apt.conf.d/99updraft-upgrades";
constexpr const char* kDnf = "/etc/dnf/automatic.conf";

}

bool LinuxUpdates::yes(std::string v)
{
    v = Text::lower(v);
    return v == "yes" || v == "true" || v == "1";
}

LinuxUpdates::How LinuxUpdates::how() const
{
    if (m_host.has("/usr/bin/apt-get"))
    {
        return How::Apt;
    }

    if (m_host.has("/usr/bin/dnf5"))
    {
        return How::Dnf5;
    }

    return m_host.has("/usr/bin/dnf") ? How::Dnf : How::None;
}

bool LinuxUpdates::on(How h) const
{
    std::string why;

    if (h == How::Apt)
    {
        const std::string said = m_host.ask("/usr/bin/apt-config", { "dump", "APT::Periodic" }).value_or("");

        const auto every = [&said](const std::string& what)
        {
            const std::string head = "APT::Periodic::" + what + " \"";
            const std::size_t at = said.find(head);

            return at != std::string::npos && said[at + head.size()] != '0' && said[at + head.size()] != '"';
        };

        return every("Update-Package-Lists") && every("Unattended-Upgrade") && m_host.unitOn("apt-daily.timer") &&
               m_host.unitOn("apt-daily-upgrade.timer");
    }

    const bool installs = yes(IniText::read(m_host.text(kDnf, &why).asString())["commands"]["apply_updates"]);

    if (h == How::Dnf5)
    {
        return installs && m_host.unitOn("dnf5-automatic.timer");
    }

    return m_host.unitOn("dnf-automatic-install.timer") || (installs && m_host.unitOn("dnf-automatic.timer"));
}

SystemPart::Seen LinuxUpdates::look(const SystemItem&)
{
    static const std::map<How, std::pair<const char*, const char*>> needs
    {
        {
            How::Apt,
            { "/usr/bin/unattended-upgrade", "unattended-upgrades" }
        },
        {
            How::Dnf,
            { "/usr/bin/dnf-automatic", "dnf-automatic" }
        },
        {
            How::Dnf5,
            { "/usr/lib/systemd/system/dnf5-automatic.timer", "dnf5-plugin-automatic" }
        }
    };

    const How currentHow = how();

    if (currentHow == How::None)
    {
        return { { Is::Impossible, "not-here" }, {} };
    }

    if (!m_host.has(needs.at(currentHow).first))
    {
        return { { Is::Impossible, std::string("needs-package: ") + needs.at(currentHow).second }, {} };
    }

    std::string why;
    const Json now = currentHow == How::Apt    ? read({ kApt }, Timers::apt(), &why)
                     : currentHow == How::Dnf5 ? read({ kDnf }, { "dnf5-automatic.timer" }, &why)
                                               : read({}, { "dnf-automatic-install.timer" }, &why);

    if (!why.empty())
    {
        return { { Is::Unknown, why }, {} };
    }

    return { { on(currentHow) ? Is::InPlace : Is::Differs, "" }, now };
}

SystemPart::Done LinuxUpdates::apply(const SystemItem&, const Json& now)
{
    switch (how())
    {
    case How::Apt:
        return write(
            { { kApt, "APT::Periodic::Update-Package-Lists \"1\";\nAPT::Periodic::Unattended-Upgrade \"1\";\n" } },
            Timers::apt());
    case How::Dnf5:
        return write({ { kDnf, IniText::with(now["files"][kDnf].asString(), "commands", "apply_updates", "yes") } },
                     { "dnf5-automatic.timer" });
    case How::Dnf:
        return write({}, { "dnf-automatic-install.timer" });
    case How::None:
        break;
    }

    return { false, "not-here" };
}

} // namespace updraft::agent
