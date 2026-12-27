// Firewall, screen lock, updates, registry values and preferences, for every system on made-up tools, files and registries.
#include "Test.h"
#include "Files.h"
#include "updraft/agent/HostFirewall.h"
#include "updraft/agent/ValueParts.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <filesystem>
#include <map>
#include <set>

using namespace updraft;
using namespace updraft::agent;
using base::Fs;
using base::Json;
using base::Text;
using Is = SystemState::Is;
using Kind = SystemItem::Kind;
using Outcome = base::Process::Outcome;

namespace
{

Outcome printed(std::string text, int exitCode = 0)
{
    Outcome o;
    o.started = true;
    o.exitCode = exitCode;
    o.output = std::move(text);
    return o;
}

// A folder in place of / and tools that answer from a table and remember what they were told. systemctl works on `on`.
struct Fake
{
    test::TempDir dir{ Fs::utf8(std::filesystem::temp_directory_path()) + "/values-XXXXXX" };
    std::map<std::string, Outcome> tools; // "ufw status": by the program's name and its arguments
    std::set<std::string> on;
    std::vector<std::string> told;
    std::map<std::string, std::pair<std::string, std::string>> prefs; // "file key" -> type, value

    SystemHost host()
    {
        return SystemHost(
            [this](const std::string& p, const std::vector<std::string>& a)
            {
                return run(p, a);
            },
            dir.path());
    }

    Fake& file(const std::string& path, const std::string& text = "")
    {
        REQUIRE(Fs::makeDirs(Fs::utf8(Fs::path(dir.path() + path).parent_path())));
        REQUIRE(Fs::writeFileAtomic(dir.path() + path, text));
        return *this;
    }

    std::string read(const std::string& path) const
    {
        return Fs::readFile(dir.path() + path, 1 << 20).value_or("(none)");
    }

    bool was(const std::string& what) const { return std::find(told.begin(), told.end(), what) != told.end(); }

    std::string none =
        "The domain/default pair of (%1, %2) does not exist"; // what `defaults` says of a value that isn't there

private:
    Outcome run(const std::string& program, const std::vector<std::string>& args)
    {
        const std::string name = program.substr(program.rfind('/') + 1), line = name + " " + Text::join(args, " ");
        told.push_back(line);

        if (const auto it = tools.find(line); it != tools.end())
        {
            return it->second;
        }

        if (name == "systemctl")
        {
            return systemctl(args);
        }

        if (name == "defaults")
        {
            return defaults(args);
        }

        return Outcome{};
    }

    Outcome systemctl(const std::vector<std::string>& a)
    {
        if (a[0] == "is-enabled" || a[0] == "is-active")
        {
            return printed(on.contains(a[1]) ? (a[0] == "is-active" ? "active\n" : "enabled\n") : "disabled\n",
                           on.contains(a[1]) ? 0 : 1);
        }

        if (a[0] == "enable")
        {
            on.insert(a.back());
        }
        else
        {
            on.erase(a.back());
        }

        return printed("");
    }

    Outcome defaults(const std::vector<std::string>& a)
    {
        const std::string at = a[1].substr(a[1].rfind('/') + 1) + " " + a[2];

        if (a[1].starts_with("/Library/Managed"))
        {
            return printed("", prefs.contains("managed " + at) ? 0 : 1);
        }

        if (a[0] == "delete")
        {
            prefs.erase(at);
            return printed("");
        }

        if (a[0] == "write")
        {
            static const std::map<std::string, std::string> types
            {
                {
                    "-string",
                    "string"
                },
                {
                    "-int",
                    "integer"
                },
                {
                    "-float",
                    "float"
                },
                {
                    "-bool",
                    "boolean"
                }
            };

            prefs[at] = { types.at(a[3]), a[3] == "-bool" ? (a[4] == "true" ? "1" : "0") : a[4] };
            return printed("");
        }

        const auto it = prefs.find(at);

        if (it == prefs.end())
        {
            return printed(Text::replaceAll(Text::replaceAll(none, "%1", a[1]), "%2", a[2]) + "\n", 1);
        }

        return printed(a[0] == "read-type" ? "Type is " + it->second.first + "\n" : it->second.second + "\n");
    }
};

SystemItem item(Kind kind, int minutes = 0)
{
    SystemItem i;
    i.kind = kind;
    i.minutes = minutes;
    return i;
}

std::string is(SystemPart& p, const SystemItem& i)
{
    const auto s = p.look(i).state;
    return std::string(SystemState::word(s.is)) + (s.why.empty() ? "" : " " + s.why);
}

// Look, change, look, take back: everything a part has to be able to do.
void thereAndBack(SystemPart& p, const SystemItem& i, const std::string& after = "in-place")
{
    UPDRAFT_COMPARE(is(p, i), std::string("differs"));
    const Json before = p.look(i).now;
    const auto done = p.apply(i, before);
    REQUIRE_MESSAGE(done.ok, done.why);
    UPDRAFT_COMPARE(is(p, i), after);
    const auto back = p.restore(i, before);
    REQUIRE_MESSAGE(back.ok, back.why);
    UPDRAFT_COMPARE(p.look(i).now.dump(), before.dump());
}

const std::string kListening =
    "udp   UNCONN 0      0            0.0.0.0:68         0.0.0.0:*    users:((\"dhclient\",pid=600,fd=7))\n"
    "tcp   LISTEN 0      128        127.0.0.1:631        0.0.0.0:*    users:((\"cupsd\",pid=700,fd=7))\n"
    "tcp   LISTEN 0      128          0.0.0.0:22         0.0.0.0:*    users:((\"sshd\",pid=789,fd=3))\n"
    "tcp   LISTEN 0      128             [::]:22            [::]:*    users:((\"sshd\",pid=789,fd=4))\n"
    "tcp   LISTEN 0      128                *:80               *:*    users:((\"nginx\",pid=900,fd=4))\n";

Fake& ufw(Fake& f, const std::string& rules)
{
    f.file("/usr/sbin/ufw")
        .file("/etc/default/ufw", "IPV6=yes\nDEFAULT_INPUT_POLICY=\"DROP\"\n")
        .file("/etc/ufw/ufw.conf", "ENABLED=no\n")
        .file("/usr/bin/systemctl")
        .file("/usr/sbin/nft");
    f.tools["nft list ruleset"] = printed("");
    f.tools["ss -H -l -n -t -u -p"] = printed(kListening);
    f.tools["ufw show added"] = printed("Added user rules (see 'ufw status' for running firewall):\n" + rules);
    f.tools["ufw --force enable"] = printed("Firewall is active and enabled on system startup\n");
    f.tools["ufw disable"] = printed("Firewall stopped and disabled on system startup\n");
    return f;
}

} // namespace

class TstSystemValues
{
public:
    void whoIsListening()
    {
        const auto all = Listener::fromSs(
            kListening +
            "tcp LISTEN 0 5 127.0.0.53%lo:53 0.0.0.0:* users:((\"systemd-resolve\",pid=1,fd=1))\ntcp LISTEN 0 5 [::1]:22 [::]:*\nnonsense\n");
        std::vector<std::string> words;

        for (const auto& l : all)
        {
            words.push_back(l.words() + (l.needed({}) ? "!" : ""));
        }

        UPDRAFT_COMPARE(Text::join(words, " "),
                        std::string("dhclient (68/udp) sshd (22/tcp)! sshd (22/tcp)! nginx (80/tcp)"));
        const auto two = Listener::fromSs(
            "tcp LISTEN 0 128 *:2222 *:* users:((\"sshd\",pid=7,fd=3),(\"systemd\",pid=1,fd=99))\ntcp LISTEN 0 128 *:2223 *:* users:((\"systemd\",pid=1,fd=98))\n");
        REQUIRE((two.size() == 3 && two[0].program == "sshd" && two[1].program == "systemd" &&
                 two[2].needed({}))); // socket-activated, on another port
        const auto mac =
            Listener::fromLsof("p1\nclaunchd\nf7\nn*:22\nf8\nn127.0.0.1:631\np500\ncupdraftfleetd\nf5\nn*:8460\n");
        REQUIRE(
            (mac.size() == 2 && mac[0].needed({}) && mac[1].needed({}) && mac[1].pid == 500 && mac[1].port == 8460));
        Listener dns{ "dnsmasq", "", 69, true, 1 }, asks{ "updraftd", "", 51000, true, 2 };
        REQUIRE((!dns.needed({}) && dns.needed({ "dnsmasq" }) && !asks.needed({})));

        for (const char* in : { "22", "80,22", "20:25", "20-25", "1:2,22" })
        {
            REQUIRE_MESSAGE(Listener::holds(in, 22), in);
        }

        for (const char* out : { "", "2", "222", "23:25", "a", "22x" })
        {
            REQUIRE_MESSAGE(!Listener::holds(out, 22), out);
        }
    }

    void ufwIsSwitchedOnWhenNobodyIsCutOff()
    {
        const auto app = [](const std::string& name)
        {
            return name == "OpenSSH"
                       ? std::string(
                             "Profile: OpenSSH\nTitle: Secure shell server\nDescription: OpenSSH is\n\nPort:\n  22/tcp\n")
                   : name == "My Apps" ? std::string("Ports:\n  80,22/tcp\n  99/udp\n")
                                       : std::string();
        };

        const Listener ssh{ "sshd", "", 22, false, 1 }, tftp{ "dnsmasq", "", 69, true, 1 };

        for (const char* in :
             {
                 "ufw allow 22/tcp", "ufw allow 22", "ufw limit 22/tcp", "ufw allow OpenSSH", "ufw allow 'My Apps'",
                 "ufw allow from 10.0.0.0/8 to any port 22 proto tcp", "ufw allow 20:25/tcp",
                 "ufw allow in on eth0 to any port 22", "ufw allow from 10.0.0.5", "ufw allow 22/tcp comment 'deny'"
             })
        {
            REQUIRE_MESSAGE(LinuxFirewall::ufwLets(std::string("ufw allow 80/tcp\n") + in + "\n", app, ssh), in);
        }

        for (const char* out :
        {
            "", "ufw allow 22/udp", "ufw allow out 22/tcp", "ufw deny 22/tcp\nufw allow 22/tcp", "ufw allow 222",
            "ufw allow Unknown", "ufw route allow 22/tcp", "ufw reject 22", "ufw allow in on lo",
            "ufw allow in on lo to any port 22"
        })
        {
            REQUIRE_MESSAGE(!LinuxFirewall::ufwLets(out, app, ssh), out);
        }

        REQUIRE((LinuxFirewall::ufwLets("ufw allow 69/udp", app, tftp) &&
                 !LinuxFirewall::ufwLets("ufw allow 69/tcp", app, tftp)));

        Fake shut;
        LinuxFirewall no(ufw(shut, "ufw allow 80/tcp\n").host(), {});
        UPDRAFT_COMPARE(is(no, item(Kind::Firewall)), std::string("failed no-rule: sshd (22/tcp)"));
        shut.tools.erase("ss -H -l -n -t -u -p");
        UPDRAFT_COMPARE(is(no, item(Kind::Firewall)), std::string("failed listeners-unknown"));

        Fake f;
        LinuxFirewall p(ufw(f, "ufw allow 22/tcp\n").host(), {});
        UPDRAFT_COMPARE(is(p, item(Kind::Firewall)), std::string("differs"));
        const Json before = p.look(item(Kind::Firewall)).now;
        f.on = { "ufw.service" }; // just installed: it starts with the system, and hasn't yet
        REQUIRE((p.apply(item(Kind::Firewall), before).ok && f.was("ufw --force enable") &&
                 f.was("systemctl enable --now --no-ask-password ufw.service")));
        f.file("/etc/ufw/ufw.conf", "ENABLED=yes\n");
        UPDRAFT_COMPARE(is(p, item(Kind::Firewall)), std::string("in-place"));
        REQUIRE((p.restore(item(Kind::Firewall), before).ok && f.was("ufw disable")));
    }

    void otherFirewallsOfLinux()
    {
        Fake f;
        f.file("/usr/bin/firewall-offline-cmd").file("/usr/bin/systemctl").file("/usr/sbin/nft");
        f.tools["nft list ruleset"] = printed("");
        f.tools["ss -H -l -n -t -u -p"] = printed(kListening);
        f.tools["firewall-offline-cmd --list-all"] = printed(
            "public\n  target: default\n  icmp-block-inversion: no\n  interfaces: \n  services: cockpit ssh\n  ports: 8443/tcp\n  protocols: \n");
        f.tools["firewall-offline-cmd --info-service=ssh"] = printed("ssh\n  ports: 22/tcp\n  protocols: \n");
        LinuxFirewall p(f.host(), {});
        thereAndBack(p, item(Kind::Firewall));
        f.tools["firewall-offline-cmd --list-all"] =
            printed("public\n  target: default\n  services: cockpit\n  ports: \n");
        UPDRAFT_COMPARE(is(p, item(Kind::Firewall)), std::string("failed no-rule: sshd (22/tcp)"));
        f.file("/proc/net/ip_tables_names", "filter\n");
        UPDRAFT_COMPARE(is(p, item(Kind::Firewall)), std::string("elsewhere own-rules"));
        Fake bare;
        LinuxFirewall none(bare.host(), {});
        UPDRAFT_COMPARE(is(none, item(Kind::Firewall)), std::string("impossible no-firewall"));
    }

    void theMacsFirewall()
    {
        Fake f;
        MacFirewall p(f.host());
        f.tools["socketfilterfw --getglobalstate"] = printed("Firewall is disabled. (State = 0)\n");
        f.tools["socketfilterfw --getblockall"] = printed("Firewall has block all state set to disabled.\n");
        f.tools["socketfilterfw --setglobalstate on"] = printed("Firewall is enabled. (State = 1)\n");
        f.tools["lsof -nP -iTCP -sTCP:LISTEN -F pcn"] = printed("p1\nclaunchd\nf7\nn*:22\n");
        UPDRAFT_COMPARE(is(p, item(Kind::Firewall)), std::string("differs"));
        REQUIRE(p.apply(item(Kind::Firewall), Json()).ok);
        f.tools["lsof -nP -iTCP -sTCP:LISTEN -F pcn"] = printed("p500\ncupdraftfleetd\nf5\nn*:8460\n");
        f.tools["ps -p 500 -o comm="] = printed("/opt/bin/updraftfleetd\n");
        UPDRAFT_COMPARE(is(p, item(Kind::Firewall)), std::string("failed no-rule: updraftfleetd (8460/tcp)"));
        f.tools["socketfilterfw --getappblocked /opt/bin/updraftfleetd"] =
            printed("Incoming connection to the application is permitted\n");
        UPDRAFT_COMPARE(is(p, item(Kind::Firewall)), std::string("differs"));
        f.tools["socketfilterfw --getblockall"] = printed("Firewall has block all state set to enabled.\n");
        UPDRAFT_COMPARE(is(p, item(Kind::Firewall)), std::string("failed no-rule: updraftfleetd (8460/tcp)"));
        f.file("/Library/Managed Preferences/com.apple.security.firewall.plist")
            .prefs["managed com.apple.security.firewall EnableFirewall"] = {};
        UPDRAFT_COMPARE(is(p, item(Kind::Firewall)), std::string("elsewhere managed"));
    }

    void windowsFirewall()
    {
        std::vector<bool> on{ true, false, true };
        std::optional<bool> policy;
        std::vector<WindowsFirewall::Rule> rules;
        WindowsFirewall::Api api;
        api.profiles = [&]
        {
            return std::optional(on);
        };

        api.set = [&](const std::vector<bool>& to)
        {
            on = to;
            return std::string();
        };

        api.current = []
        {
            return 2;
        };

        api.rules = [&]
        {
            return std::optional(rules);
        };

        api.listeners = []
        {
            return std::optional(
                std::vector<Listener>
                {
                    { "svchost.exe", "C:\\Windows\\System32\\svchost.exe", 3389, false, 5 },
                    { "sshd.exe", "C:\\Windows\\System32\\OpenSSH\\sshd.exe", 22, false, 6 },
                    { "game.exe", "C:\\game.exe", 4000, false, 7 }
                });
        };

        api.policy = [&]
        {
            return policy;
        };

        WindowsFirewall p(api, {});
        const auto now = [&]
        {
            return is(p, item(Kind::Firewall));
        };

        UPDRAFT_COMPARE(now(), std::string("failed no-rule: svchost.exe (3389/tcp)"));
        rules.push_back({ "3389", "C:\\Windows\\system32\\svchost.exe", "termservice", true, false, 7 });
        UPDRAFT_COMPARE(now(), std::string("failed no-rule: sshd.exe (22/tcp)"));
        rules.push_back({ "22", "", "", true, false, 1 }); // for networks this one isn't
        UPDRAFT_COMPARE(now(), std::string("failed no-rule: sshd.exe (22/tcp)"));
        rules.back().profiles = 3;
        thereAndBack(p, item(Kind::Firewall));
        REQUIRE(on == std::vector<bool>{ true, false, true });
        rules.push_back({ "", "", "", true, true, 1, true }); // blocks all, but elsewhere
        UPDRAFT_COMPARE(now(), std::string("differs"));
        rules.back() = { "20-30", "", "", true, false, 2, true };
        UPDRAFT_COMPARE(now(), std::string("failed no-rule: sshd.exe (22/tcp)"));
        rules.pop_back();
        policy = false;
        UPDRAFT_COMPARE(now(), std::string("elsewhere managed"));
        policy = true;
        UPDRAFT_COMPARE(now(), std::string("in-place"));
    }

    void windowsValues()
    {
        test::TempDir dir;
        std::string why;
        bool due = false, off = false;
        WindowsHost h;
        h.registry = uds::Registry::open(dir.path(), &why);
        REQUIRE_MESSAGE(h.registry, why);
        h.restartDue = [&]
        {
            return due;
        };

        h.wantRestart = [&]
        {
            due = true;
        };

        h.updatesOff = [&]
        {
            return off;
        };

        const std::string system = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System",
                          au = "SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate\\AU";
        const auto dword = [](int n)
        {
            return Json().set("type", "dword").set("data", std::to_string(n));
        };

        WindowsScreenLock lock(h);
        thereAndBack(lock, item(Kind::ScreenLock, 5), "restart");
        due = false;
        h.put(system, "InactivityTimeoutSecs", dword(120));
        UPDRAFT_COMPARE(is(lock, item(Kind::ScreenLock, 5)), std::string("in-place")); // stricter stays
        h.put(system, "InactivityTimeoutSecs", dword(900));
        h.managed = true;
        WindowsScreenLock shared(h);
        REQUIRE(shared.look(item(Kind::ScreenLock, 5)).managed);
        h.put(system, "InactivityTimeoutSecs", dword(0));
        REQUIRE(!shared.look(item(Kind::ScreenLock, 5)).managed); // which is no limit at all

        WindowsUpdates updates(h);
        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("in-place")); // as Windows does by itself
        h.put(au, "NoAutoUpdate", dword(1));
        h.put(au, "Other", dword(7));
        thereAndBack(updates, item(Kind::Updates));
        REQUIRE((h.number(au, "NoAutoUpdate") == 1 && h.number(au, "Other") == 7));
        off = true;
        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("failed service-off"));

        SystemItem i = item(Kind::Registry);
        i.path = "SOFTWARE\\Example\\Deep";
        i.key = "Mode";
        i.type = "multi";
        i.text = "a\nb";
        RegistryPart registry(h);
        thereAndBack(registry, i);
        REQUIRE(!h.registry->keyExists("HKLM\\SOFTWARE\\Example\\Deep")); // the key went with it
        h.put(i.path, i.key, Json().set("type", "sz").set("data", "a\nb"));
        thereAndBack(registry, i); // another type is another value
        i.path = "SOFTWARE\\Policies\\Example";
        REQUIRE(!registry.look(i).managed);
        h.put(i.path, i.key, Json().set("type", "sz").set("data", "theirs"));
        REQUIRE(registry.look(i).managed);
    }

    void preferencesOfAMac()
    {
        Fake f;
        PreferencePart p(f.host());
        SystemItem i = item(Kind::Preference);
        i.path = "com.example.app";
        i.key = "Welcome";

        for (const auto& [type, value] : std::vector<std::pair<std::string, std::string>>
        {
            { "text", "Hello" },
            { "number", "-3" },
            { "yesno", "yes" },
            { "yesno", "no" }
        })
        {
            i.type = type;
            i.text = value;
            thereAndBack(p, i);
            REQUIRE(f.prefs.empty());
            f.prefs["com.example.app Welcome"] = { "float", "0.5" };
            thereAndBack(p, i);
            f.prefs.clear();
        }

        f.prefs["com.example.app Welcome"] = { "array", "(1, 2)" };
        UPDRAFT_COMPARE(is(p, i), std::string("impossible other-kind"));
        f.file("/Library/Managed Preferences/com.example.app.plist").prefs["managed com.example.app Welcome"] = {};
        UPDRAFT_COMPARE(is(p, i), std::string("elsewhere managed"));

        Fake m;
        m.prefs["com.apple.SoftwareUpdate AutomaticDownload"] = { "boolean", "0" };
        MacUpdates updates(m.host());
        thereAndBack(updates, item(Kind::Updates));
        REQUIRE(m.prefs.size() == 1);

        { // macOS 27 takes this one out again: that is nobody's change
            const Json before = updates.look(item(Kind::Updates)).now;
            m.prefs["com.apple.SoftwareUpdate AutomaticCheckEnabled"] = { "boolean", "0" };
            REQUIRE((updates.apply(item(Kind::Updates), updates.look(item(Kind::Updates)).now).ok &&
                     is(updates, item(Kind::Updates)) == "in-place"));
            const Json ours = updates.look(item(Kind::Updates)).now;
            m.prefs.erase("com.apple.SoftwareUpdate AutomaticCheckEnabled");
            UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("in-place"));
            REQUIRE((updates.same(updates.look(item(Kind::Updates)).now, ours) && !updates.same(before, ours)));
            REQUIRE(updates.restore(item(Kind::Updates), before).ok);
        }

        for (const char* words :
        {
            "Error: Could not find key '%2' in domain 'com.apple.SoftwareUpdate'.",
            "Error: Domain 'com.apple.SoftwareUpdate' not found."
        })
        { // macOS 27
            m.none = words;
            thereAndBack(updates, item(Kind::Updates));
        }

        m.none = "Error: Could not read '%1': Permission denied";
        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("unknown failed"));
        m.tools["defaults read-type /Library/Preferences/com.apple.SoftwareUpdate AutomaticDownload"] = Outcome{};
        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("unknown failed"));
    }

    void screenLockOfLinux()
    {
        Fake none;
        LinuxScreenLock no(none.host());
        UPDRAFT_COMPARE(is(no, item(Kind::ScreenLock, 5)), std::string("impossible no-desktop"));

        Fake f;
        f.file("/usr/bin/gnome-shell")
            .file("/usr/bin/dconf")
            .file("/usr/bin/plasmashell")
            .file("/etc/xdg/kscreenlockerrc", "# ours\n[Greeter]\nTheme=x\n\n[Daemon][$i]\nTimeout=30\nLockGrace=5\n");
        f.tools["dconf update"] = printed("");
        LinuxScreenLock p(f.host());
        const auto i = item(Kind::ScreenLock, 5);
        const Json before = p.look(i).now;
        thereAndBack(p, i);
        REQUIRE((f.read("/etc/dconf/profile/user") == "(none)" &&
                 Text::contains(f.read("/etc/xdg/kscreenlockerrc"), "Timeout=30") && f.was("dconf update")));
        REQUIRE(p.apply(i, before).ok);
        UPDRAFT_COMPARE(f.read("/etc/dconf/profile/user"), std::string("user-db:user\nsystem-db:local\n"));
        UPDRAFT_COMPARE(
            f.read("/etc/xdg/kscreenlockerrc"),
            std::string("# ours\n[Greeter]\nTheme=x\n\n[Daemon][$i]\nTimeout=5\nAutolock=true\nLockGrace=5\n"));
        UPDRAFT_COMPARE(is(p, item(Kind::ScreenLock, 10)), std::string("in-place"));
        UPDRAFT_COMPARE(is(p, item(Kind::ScreenLock, 3)), std::string("differs"));
        f.file("/etc/dconf/db/local.d/99-admin",
               "[org/gnome/desktop/session]\nidle-delay=uint32 0\n"); // it comes later and wins
        UPDRAFT_COMPARE(is(p, i), std::string("differs"));

        Fake strict; // an administrator's own rule, stricter than ours
        strict.file("/usr/bin/gnome-shell")
            .file("/usr/bin/dconf")
            .file("/etc/dconf/profile/user", "user-db:user\nsystem-db:local\n")
            .file(
                "/etc/dconf/db/local.d/00-lock",
                "[org/gnome/desktop/session]\nidle-delay=uint32 60\n[org/gnome/desktop/screensaver]\nlock-enabled=true\nlock-delay=uint32 0\n")
            .file(
                "/etc/dconf/db/local.d/locks/all",
                "/org/gnome/desktop/session/idle-delay\n/org/gnome/desktop/screensaver/lock-enabled\n/org/gnome/desktop/screensaver/lock-delay");
        LinuxScreenLock theirs(strict.host());
        UPDRAFT_COMPARE(is(theirs, i), std::string("in-place"));

        Fake usual; // nobody said anything: both lock after 5 minutes, and an hour doesn't make it later
        usual.file("/usr/bin/gnome-shell").file("/usr/bin/dconf").file("/usr/bin/plasmashell");
        usual.tools["dconf update"] = printed("");
        LinuxScreenLock hour(usual.host());
        REQUIRE(hour.apply(item(Kind::ScreenLock, 60), hour.look(item(Kind::ScreenLock, 60)).now).ok);
        REQUIRE((Text::contains(usual.read("/etc/dconf/db/local.d/90-updraft-lock"), "idle-delay=uint32 300\n") &&
                 Text::contains(usual.read("/etc/xdg/kscreenlockerrc"), "Timeout=5\n")));
        UPDRAFT_COMPARE(is(hour, item(Kind::ScreenLock, 60)), std::string("in-place"));
    }

    void updatesOfLinux()
    {
        Fake deb;
        deb.file("/usr/bin/apt-get");
        LinuxUpdates p(deb.host());
        UPDRAFT_COMPARE(is(p, item(Kind::Updates)), std::string("impossible needs-package: unattended-upgrades"));
        deb.file("/usr/bin/unattended-upgrade").on = { "apt-daily.timer" };
        deb.tools["apt-config dump APT::Periodic"] =
            printed("APT::Periodic \"\";\nAPT::Periodic::Update-Package-Lists \"0\";\n");
        UPDRAFT_COMPARE(is(p, item(Kind::Updates)), std::string("differs"));
        const Json before = p.look(item(Kind::Updates)).now;
        REQUIRE(p.apply(item(Kind::Updates), before).ok);
        deb.tools["apt-config dump APT::Periodic"] =
            printed("APT::Periodic \"\";\n" + deb.read("/etc/apt/apt.conf.d/99updraft-upgrades"));
        UPDRAFT_COMPARE(is(p, item(Kind::Updates)), std::string("in-place"));
        REQUIRE((p.restore(item(Kind::Updates), before).ok && deb.on == std::set<std::string>{ "apt-daily.timer" } &&
                 deb.read("/etc/apt/apt.conf.d/99updraft-upgrades") == "(none)"));

        Fake rhel;
        rhel.file("/usr/bin/dnf").file("/usr/bin/dnf-automatic");
        LinuxUpdates four(rhel.host());
        thereAndBack(four, item(Kind::Updates));

        Fake fedora;
        fedora.file("/usr/bin/dnf")
            .file("/usr/bin/dnf5")
            .file("/usr/lib/systemd/system/dnf5-automatic.timer")
            .file("/etc/dnf/automatic.conf", "[commands]\n# apply_updates = yes\napply_updates = no\n[email]\nx = y\n");
        LinuxUpdates five(fedora.host());
        const Json was = five.look(item(Kind::Updates)).now;
        thereAndBack(five, item(Kind::Updates));
        REQUIRE(five.apply(item(Kind::Updates), was).ok);
        UPDRAFT_COMPARE(fedora.read("/etc/dnf/automatic.conf"),
                        std::string("[commands]\napply_updates=yes\n# apply_updates = yes\n[email]\nx = y\n"));
    }

    // Values somebody else manages are theirs, but not the ones that are ours already.
    void whatIsManagedElsewhere()
    {
        test::TempDir dir;
        std::string why;
        WindowsHost h;
        h.managed = true;
        h.registry = uds::Registry::open(dir.path() + "", &why);
        const std::string key = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System";
        const auto set = [&](int n)
        {
            h.put(key, "InactivityTimeoutSecs", Json().set("type", "dword").set("data", std::to_string(n)));
        };

        std::int64_t now = 1000;
        const auto pass = [&](int minutes)
        {
            SystemKeeper k(SystemRecordFile::at(dir.path() + "/system.json"),
                           { { Kind::ScreenLock, std::make_shared<WindowsScreenLock>(h) } }, "windows");
            SystemKeeper::Wish w;
            w.items =
                *SystemItems::parse(Json().set("apply", "keep").set("screen_lock", std::to_string(minutes)), nullptr);
            return std::string(SystemState::word(k.pass(w, now += 1800).states.at("screen_lock").is));
        };

        set(1800);
        UPDRAFT_COMPARE(pass(10), std::string("elsewhere"));
        set(0);
        UPDRAFT_COMPARE(pass(10), std::string("in-place"));
        UPDRAFT_COMPARE(pass(5), std::string("in-place")); // it was ours
        REQUIRE(h.number(key, "InactivityTimeoutSecs") == 300);
        set(1800);
        UPDRAFT_COMPARE(pass(5), std::string("elsewhere")); // it isn't any more
    }
};

UPDRAFT_CASE(TstSystemValues, whoIsListening)
UPDRAFT_CASE(TstSystemValues, ufwIsSwitchedOnWhenNobodyIsCutOff)
UPDRAFT_CASE(TstSystemValues, otherFirewallsOfLinux)
UPDRAFT_CASE(TstSystemValues, theMacsFirewall)
UPDRAFT_CASE(TstSystemValues, windowsFirewall)
UPDRAFT_CASE(TstSystemValues, windowsValues)
UPDRAFT_CASE(TstSystemValues, preferencesOfAMac)
UPDRAFT_CASE(TstSystemValues, screenLockOfLinux)
UPDRAFT_CASE(TstSystemValues, updatesOfLinux)
UPDRAFT_CASE(TstSystemValues, whatIsManagedElsewhere)
