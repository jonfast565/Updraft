#include "updraft/machine_care/LinuxScreenLock.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::agent
{

using base::Json;
using base::Text;
using Is = SystemState::Is;

namespace
{

constexpr const char* kProfile = "/etc/dconf/profile/user";
constexpr const char* kDb = "/etc/dconf/db/local.d";
constexpr const char* kOurs = "/etc/dconf/db/local.d/90-updraft-lock";
constexpr const char* kOurLocks = "/etc/dconf/db/local.d/locks/90-updraft-lock";
constexpr int kUsual = 5; // minutes
constexpr const char* kKde = "/etc/xdg/kscreenlockerrc";
constexpr const char* kKdeGroup = "Daemon][$i";
constexpr const char* kSession = "org/gnome/desktop/session";
constexpr const char* kSaver = "org/gnome/desktop/screensaver";

std::int64_t numberAtEnd(const std::string& text) // "uint32 300"
{
    std::int64_t n = 0;

    return Text::toInt64(text.substr(text.rfind(' ') + 1), &n) ? n : 0;
}

}

std::vector<std::string> LinuxScreenLock::files() const
{
    std::vector<std::string> all;

    if (gnome())
    {
        all.insert(all.end(), { kProfile, kOurs, kOurLocks });
    }

    if (kde())
    {
        all.push_back(kKde);
    }

    return all;
}

void LinuxScreenLock::put(const IniText::Groups& values, IniText::Groups* all)
{
    for (const auto& [group, entries] : values)
    {
        for (const auto& [key, value] : entries)
        {
            (*all)[group][key] = value;
        }
    }
}

// What the system says to GNOME; empty when it isn't asked.
IniText::Groups LinuxScreenLock::gnomeValues(std::string* why) const
{
    IniText::Groups all;

    if (!Text::contains("\n" + m_host.text(kProfile, why).asString(), "\nsystem-db:local"))
    {
        return all;
    }

    for (const std::string& name : m_host.list(kDb))
    {
        put(IniText::read(m_host.text(std::string(kDb) + "/" + name, why).asString()), &all);
    }

    return all;
}

// The wish, or what counts already where that is sooner: keeping a lock must not make it later. Both desktops lock
// after 5 minutes when nobody says otherwise. What single people chose for themselves isn't known here.
int LinuxScreenLock::gnomeSeconds(int minutes) const
{
    std::string why;
    IniText::Groups all = gnomeValues(&why);
    const std::string idle = all[kSession]["idle-delay"];
    const std::string delay = all[kSaver]["lock-delay"];
    const std::int64_t now = idle.empty() ? kUsual * 60 : numberAtEnd(idle);

    if (all[kSaver]["lock-enabled"] == "false" || now <= 0)
    {
        return minutes * 60;
    }

    return int(std::min<std::int64_t>(minutes * 60, now + std::max<std::int64_t>(0, numberAtEnd(delay))));
}

int LinuxScreenLock::kdeMinutes(int minutes) const
{
    std::string why;
    auto all = IniText::read(m_host.text(kKde, &why).asString());

    const auto value = [&all](const char* key)
    {
        const std::string firm = all[kKdeGroup][key];

        return firm.empty() ? all["Daemon"][key] : firm;
    };

    const std::int64_t now = value("Timeout").empty() ? kUsual : numberAtEnd(value("Timeout"));

    return value("Autolock") == "false" || now <= 0 ? minutes : int(std::min<std::int64_t>(minutes, now));
}

// As dconf reads them: all files of the folder in order, the last one wins, and only what is locked can't be changed by
// the people there.
bool LinuxScreenLock::gnomeLocks(int seconds) const
{
    std::string why;
    IniText::Groups all = gnomeValues(&why);
    std::string locks;

    if (all.empty())
    {
        return false;
    }

    for (const std::string& name : m_host.list(std::string(kDb) + "/locks"))
    {
        locks += "\n" + m_host.text(std::string(kDb) + "/locks/" + name, &why).asString() + "\n";
    }

    const auto locked = [&](const char* group, const char* key)
    {
        return Text::contains(locks, std::string("\n/") + group + "/" + key + "\n");
    };

    const std::int64_t idle = numberAtEnd(all[kSession]["idle-delay"]);
    const std::int64_t delay = numberAtEnd(all[kSaver]["lock-delay"]);

    return why.empty() && idle > 0 && idle + delay <= seconds && all[kSaver]["lock-enabled"] == "true" &&
           locked(kSession, "idle-delay") && locked(kSaver, "lock-enabled") && locked(kSaver, "lock-delay");
}

bool LinuxScreenLock::kdeLocks(int minutes) const
{
    std::string why;
    auto all = IniText::read(m_host.text(kKde, &why).asString());
    const std::int64_t after = numberAtEnd(all[kKdeGroup]["Timeout"]);

    return why.empty() && all[kKdeGroup]["Autolock"] == "true" && after > 0 && after <= minutes;
}

SystemPart::Seen LinuxScreenLock::look(const SystemItem& i)
{
    if (!gnome() && !kde())
    {
        return { { Is::Impossible, "no-desktop" }, {} };
    }

    std::string why;
    const Json now = read(files(), {}, &why);

    if (!why.empty())
    {
        return { { Is::Unknown, why }, {} };
    }

    const bool locks = (!gnome() || gnomeLocks(i.minutes * 60)) && (!kde() || kdeLocks(i.minutes));

    return { { locks ? Is::InPlace : Is::Differs, "" }, now };
}

SystemPart::Done LinuxScreenLock::apply(const SystemItem& i, const Json& now)
{
    std::map<std::string, std::string> files;

    if (gnome() && !gnomeLocks(i.minutes * 60))
    {
        std::string profile = now["files"][kProfile].asString();

        if (profile.empty())
        {
            profile = "user-db:user\n";
        }

        if (!Text::contains("\n" + profile, "\nsystem-db:local"))
        {
            files[kProfile] = profile + (profile.ends_with('\n') ? "" : "\n") + "system-db:local\n";
        }

        files[kOurs] = std::string("[") + kSession + "]\nidle-delay=uint32 " + std::to_string(gnomeSeconds(i.minutes)) +
                       "\n\n[" + kSaver + "]\nlock-enabled=true\nlock-delay=uint32 0\n";
        files[kOurLocks] =
            std::string("/") + kSession + "/idle-delay\n/" + kSaver + "/lock-enabled\n/" + kSaver + "/lock-delay\n";
    }

    if (kde() && !kdeLocks(i.minutes))
    {
        const std::string text = IniText::with(now["files"][kKde].asString(), kKdeGroup, "Autolock", "true");

        files[kKde] = IniText::with(text, kKdeGroup, "Timeout", std::to_string(kdeMinutes(i.minutes)));
    }

    return write(files, {});
}

std::string LinuxScreenLock::settled() const
{
    return gnome() ? m_host.tell("/usr/bin/dconf", { "update" }) : "";
}

} // namespace updraft::agent
