#include "updraft/agent/ValueParts.h"

#include "updraft/agent/HostFirewall.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <array>
#include <set>

namespace updraft::agent
{

using base::Json;
using base::Text;
using Is = SystemState::Is;
using Kind = SystemItem::Kind;

// ---- single values ----------------------------------------------------------------------------------------------------------------------

SystemPart::Seen RegistryPart::look(const SystemItem& i)
{
    if (!m_host.registry)
    {
        return { { Is::Impossible, "not-here" }, {} };
    }

    const Json now = m_host.get(i.path, i.key);
    const bool is = !now.contains("none") && now["type"].asString() == i.type && now["data"].asString() == i.text;
    const bool policy = Text::lower(i.path).starts_with("software\\policies\\");
    return { { is ? Is::InPlace : Is::Differs, "" }, now, m_host.managed && policy && !now.contains("none") };
}

SystemPart::Done RegistryPart::apply(const SystemItem& i, const Json&)
{
    const std::string why = m_host.put(i.path, i.key, Json().set("type", i.type).set("data", i.text));
    return { why.empty(), why };
}

SystemPart::Done RegistryPart::restore(const SystemItem& i, const Json& before)
{
    const std::string why = m_host.registry ? m_host.put(i.path, i.key, before) : "not-here";
    return { why.empty(), why };
}

Json PreferencePart::wanted(const SystemItem& i)
{
    if (i.type == "yesno")
    {
        return Json().set("type", "boolean").set("value", i.text == "yes" ? "1" : "0");
    }

    return Json().set("type", i.type == "number" ? "integer" : "string").set("value", i.text);
}

SystemPart::Seen PreferencePart::look(const SystemItem& i)
{
    const MacPreferences all(m_host);
    const auto [read, now] = all.get(i.path, i.key);

    if (!read)
    {
        return { { Is::Unknown, "failed" }, {} };
    }

    if (all.managed(i.path, i.key))
    {
        return { { Is::Elsewhere, "managed" }, now };
    }

    if (now == wanted(i))
    {
        return { { Is::InPlace, "" }, now };
    }

    static const std::set<std::string, std::less<>> plain{ "string", "integer", "float", "boolean" };
    if (!now.isNull() && !plain.contains(now["type"].asString()))
    {
        return { { Is::Impossible, "other-kind" }, now }; // a list or a date could not be put back
    }

    return { { Is::Differs, "" }, now };
}

SystemPart::Done PreferencePart::apply(const SystemItem& i, const Json&)
{
    return restore(i, wanted(i));
}

SystemPart::Done PreferencePart::restore(const SystemItem& i, const Json& before)
{
    const std::string why = MacPreferences(m_host).set(i.path, i.key, before);
    return { why.empty(), why };
}

// ---- Windows' own ----------------------------------------------------------------------------------------------------------------------

Json WindowsValues::read(const char* key, const std::vector<std::string>& names) const
{
    Json now = Json::Object{};

    for (const std::string& n : names)
    {
        now.set(n, m_host.get(key, n));
    }

    return now;
}

SystemPart::Done WindowsValues::put(const char* key, const std::map<std::string, std::int64_t>& values)
{
    for (const auto& [name, n] : values)
    {
        if (const std::string why = m_host.put(key, name, Json().set("type", "dword").set("data", std::to_string(n)));
            !why.empty())
        {
            return { false, why };
        }
    }

    return {};
}

SystemPart::Done WindowsValues::restore(const SystemItem&, const Json& before)
{
    for (const auto& [name, value] : before.object())
    {
        if (const std::string why = m_host.put(key(), name, value); !why.empty())
        {
            return { false, why };
        }
    }

    return {};
}

SystemPart::Seen WindowsScreenLock::look(const SystemItem& i)
{
    if (!m_host.registry)
    {
        return { { Is::Impossible, "not-here" }, {} };
    }

    const Json now = read(key(), { "InactivityTimeoutSecs" });
    const std::int64_t seconds = m_host.number(key(), "InactivityTimeoutSecs").value_or(0);

    if (seconds > 0 && seconds <= i.minutes * 60)
    {
        return { { m_host.restartDue() ? Is::Restart : Is::InPlace, "" }, now };
    }

    return { { Is::Differs, "" }, now, m_host.managed && seconds > 0 };
}

SystemPart::Done WindowsScreenLock::apply(const SystemItem& i, const Json&)
{
    const Done done = put(key(), { { "InactivityTimeoutSecs", i.minutes * 60 } });

    if (done.ok)
    {
        m_host.wantRestart();
    }

    return done;
}

SystemPart::Seen WindowsUpdates::look(const SystemItem&)
{
    if (!m_host.registry)
    {
        return { { Is::Impossible, "not-here" }, {} };
    }

    const Json now = read(key(), { "NoAutoUpdate", "AUOptions" });
    const auto off = m_host.number(key(), "NoAutoUpdate"), how = m_host.number(key(), "AUOptions");

    if (m_host.updatesOff())
    {
        return { { Is::Failed, "service-off" }, now };
    }

    if (off.value_or(0) == 0 && how.value_or(4) == 4)
    {
        return { { Is::InPlace, "" }, now };
    }

    return { { Is::Differs, "" }, now, m_host.managed };
}

SystemPart::Done WindowsUpdates::apply(const SystemItem&, const Json&)
{
    return put(key(), { { "NoAutoUpdate", 0 }, { "AUOptions", 4 } });
}

// ---- Linux: files and timers ------------------------------------------------------------------------------------------------------------

Json LinuxFiles::read(const std::vector<std::string>& files, const std::vector<std::string>& units,
                      std::string* why) const
{
    Json texts = Json::Object{}, on = Json::Object{};

    for (const std::string& f : files)
    {
        texts.set(f, m_host.text(f, why));
    }

    for (const std::string& u : units)
    {
        on.set(u, m_host.unitOn(u));
    }

    return Json().set("files", std::move(texts)).set("units", std::move(on));
}

SystemPart::Done LinuxFiles::write(const std::map<std::string, std::string>& files,
                                   const std::vector<std::string>& units) const
{
    for (const auto& [path, text] : files)
    {
        if (const std::string why = m_host.write(path, text); !why.empty())
        {
            return { false, why };
        }
    }

    if (const std::string why = settled(); !why.empty())
    {
        return { false, why };
    }

    for (const std::string& u : units)
    {
        if (!m_host.unitOn(u))
        {
            if (const std::string why = m_host.setUnit(u, true); !why.empty())
            {
                return { false, why };
            }
        }
    }

    return {};
}

SystemPart::Done LinuxFiles::restore(const SystemItem&, const Json& before)
{
    for (const auto& [path, text] : before["files"].object())
    {
        if (const std::string why = m_host.write(path, text); !why.empty())
        {
            return { false, why };
        }
    }

    if (const std::string why = settled(); !why.empty())
    {
        return { false, why };
    }

    for (const auto& [unit, on] : before["units"].object())
    {
        if (m_host.unitOn(unit) != on.asBool())
        {
            if (const std::string why = m_host.setUnit(unit, on.asBool()); !why.empty())
            {
                return { false, why };
            }
        }
    }

    return {};
}

// ---- Linux: the screen lock -------------------------------------------------------------------------------------------------------------

namespace
{

constexpr const char *kProfile = "/etc/dconf/profile/user", *kDb = "/etc/dconf/db/local.d",
                     *kOurs = "/etc/dconf/db/local.d/90-updraft-lock",
                     *kOurLocks = "/etc/dconf/db/local.d/locks/90-updraft-lock";
constexpr int kUsual = 5; // minutes
constexpr const char *kKde = "/etc/xdg/kscreenlockerrc", *kKdeGroup = "Daemon][$i";
constexpr const char *kSession = "org/gnome/desktop/session", *kSaver = "org/gnome/desktop/screensaver";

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
        for (const auto& [group, values] : IniText::read(m_host.text(std::string(kDb) + "/" + name, why).asString()))
        {
            for (const auto& [k, v] : values)
            {
                all[group][k] = v;
            }
        }
    }

    return all;
}

// The wish, or what counts already where that is sooner: keeping a lock must not make it later. Both desktops lock after 5 minutes when nobody
// says otherwise. What single people chose for themselves isn't known here.
int LinuxScreenLock::gnomeSeconds(int minutes) const
{
    std::string why;
    IniText::Groups all = gnomeValues(&why);
    const std::string idle = all[kSession]["idle-delay"], delay = all[kSaver]["lock-delay"];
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

// As dconf reads them: all files of the folder in order, the last one wins, and only what is locked can't be changed by the people there.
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

    const std::int64_t idle = numberAtEnd(all[kSession]["idle-delay"]), delay = numberAtEnd(all[kSaver]["lock-delay"]);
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

// ---- Linux: updates ---------------------------------------------------------------------------------------------------------------------

namespace
{

constexpr const char *kApt = "/etc/apt/apt.conf.d/99updraft-upgrades", *kDnf = "/etc/dnf/automatic.conf";

struct Timers
{
    static std::vector<std::string> apt() { return { "apt-daily.timer", "apt-daily-upgrade.timer" }; }
};

bool yes(std::string v)
{
    v = Text::lower(v);
    return v == "yes" || v == "true" || v == "1";
}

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

    const How h = how();

    if (h == How::None)
    {
        return { { Is::Impossible, "not-here" }, {} };
    }

    if (!m_host.has(needs.at(h).first))
    {
        return { { Is::Impossible, std::string("needs-package: ") + needs.at(h).second }, {} };
    }

    std::string why;
    const Json now = h == How::Apt    ? read({ kApt }, Timers::apt(), &why)
                     : h == How::Dnf5 ? read({ kDnf }, { "dnf5-automatic.timer" }, &why)
                                      : read({}, { "dnf-automatic-install.timer" }, &why);

    if (!why.empty())
    {
        return { { Is::Unknown, why }, {} };
    }

    return { { on(h) ? Is::InPlace : Is::Differs, "" }, now };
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

// ---- macOS: updates ---------------------------------------------------------------------------------------------------------------------

namespace
{

constexpr const char* kSoftwareUpdate = "com.apple.SoftwareUpdate";
constexpr const char* kLooks = "AutomaticCheckEnabled";
constexpr std::array<const char*, 5> kUpdateKeys
{
    kLooks, "AutomaticDownload", "AutomaticallyInstallMacOSUpdates", "ConfigDataInstall", "CriticalUpdateInstall"
};

}

// Without the value macOS looks for updates by itself. macOS 27 always does, and takes the value out again.
bool MacUpdates::on(const char* key, const Json& value)
{
    return value["value"].asString() == "1" || (key == kLooks && value.isNull());
}

bool MacUpdates::same(const Json& a, const Json& b) const
{
    return std::all_of(kUpdateKeys.begin(), kUpdateKeys.end(),
                       [&](const char* key)
                       {
                           return a[key] == b[key] || (key == kLooks && on(key, a[key]) && on(key, b[key]));
                       });
}

SystemPart::Seen MacUpdates::look(const SystemItem&)
{
    const MacPreferences all(m_host);
    Json now = Json::Object{};
    bool allOn = true, managed = false;

    for (const char* key : kUpdateKeys)
    {
        const auto [read, value] = all.get(kSoftwareUpdate, key);

        if (!read)
        {
            return { { Is::Unknown, "failed" }, {} };
        }

        now.set(key, value);
        allOn = allOn && on(key, value);
        managed = managed || all.managed(kSoftwareUpdate, key);
    }

    return
    {
        managed ? SystemState{ Is::Elsewhere, "managed" } : SystemState{ allOn ? Is::InPlace : Is::Differs, "" },
        now
    };
}

SystemPart::Done MacUpdates::apply(const SystemItem& i, const Json& now)
{
    Json missing = Json::Object{};

    for (const char* key : kUpdateKeys)
    {
        if (!on(key, now[key]))
        {
            missing.set(key, Json().set("type", "boolean").set("value", "1"));
        }
    }

    return restore(i, missing);
}

SystemPart::Done MacUpdates::restore(const SystemItem&, const Json& before)
{
    for (const auto& [key, value] : before.object())
    {
        if (const std::string why = MacPreferences(m_host).set(kSoftwareUpdate, key, value); !why.empty())
        {
            return { false, why };
        }
    }

    return {};
}

// ---- this machine -----------------------------------------------------------------------------------------------------------------------

SystemKeeper::Parts SystemParts::here(const SystemKeeper::Cancelled& cancelled, const std::vector<std::string>& ours)
{
    const SystemHost host(PostureCollector::processExec(cancelled));

#if defined(_WIN32)
    const WindowsHost win = windows();
    return
    {
        { Kind::Firewall, WindowsFirewall::here(ours) },
        { Kind::ScreenLock, std::make_shared<WindowsScreenLock>(win) },
        { Kind::Updates, std::make_shared<WindowsUpdates>(win) },
        { Kind::Registry, std::make_shared<RegistryPart>(win) }
    };
#elif defined(__APPLE__)
    return
    {
        { Kind::Firewall, std::make_shared<MacFirewall>(host) },
        { Kind::Updates, std::make_shared<MacUpdates>(host) },
        { Kind::Preference, std::make_shared<PreferencePart>(host) }
    };
#elif defined(__linux__)
    return
    {
        { Kind::Firewall, std::make_shared<LinuxFirewall>(host, ours) },
        { Kind::ScreenLock, std::make_shared<LinuxScreenLock>(host) },
        { Kind::Updates, std::make_shared<LinuxUpdates>(host) }
    };
#else
    return {};
#endif
}

} // namespace updraft::agent
