// Firewall, screen lock, updates, registry values and preferences, for every system on made-up tools, files and
// registries.
#include "support/TempDir.h"
#include "support/Test.h"
#include "SystemValuesFake.h"
#include "updraft/base/Text.h"
#include "updraft/machine_care/LinuxFirewall.h"
#include "updraft/machine_care/LinuxScreenLock.h"
#include "updraft/machine_care/Listener.h"
#include "updraft/machine_care/MacFirewall.h"
#include "updraft/machine_care/PreferencePart.h"
#include "updraft/machine_care/RegistryPart.h"
#include "updraft/machine_care/WindowsFirewall.h"
#include "updraft/machine_care/WindowsScreenLock.h"
#include "updraft/machine_facts/LinuxUpdates.h"
#include "updraft/machine_facts/MacUpdates.h"
#include "updraft/machine_facts/WindowsUpdates.h"
#include "updraft/uds/Registry.h"

#include <set>

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using base::Text;
using Kind = SystemItem::Kind;
using Outcome = base::Process::Outcome;

namespace
{

SystemItem item(Kind kind, int minutes = 0)
{
    SystemItem systemItem;
    systemItem.kind = kind;
    systemItem.minutes = minutes;

    return systemItem;
}

std::string is(SystemPart& p, const SystemItem& i)
{
    const auto state = p.look(i).state;

    return std::string(SystemState::word(state.is)) + (state.why.empty() ? "" : " " + state.why);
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

SystemValuesFake& ufw(SystemValuesFake& f, const std::string& rules)
{
    f.file("/usr/sbin/ufw")
        .file("/etc/default/ufw", "IPV6=yes\nDEFAULT_INPUT_POLICY=\"DROP\"\n")
        .file("/etc/ufw/ufw.conf", "ENABLED=no\n")
        .file("/usr/bin/systemctl")
        .file("/usr/sbin/nft");
    f.tools["nft list ruleset"] = SystemValuesFake::printed("");
    f.tools["ss -H -l -n -t -u -p"] = SystemValuesFake::printed(kListening);
    f.tools["ufw show added"] =
        SystemValuesFake::printed("Added user rules (see 'ufw status' for running firewall):\n" + rules);
    f.tools["ufw --force enable"] = SystemValuesFake::printed("Firewall is active and enabled on system startup\n");
    f.tools["ufw disable"] = SystemValuesFake::printed("Firewall stopped and disabled on system startup\n");
    return f;
}

}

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

        Listener dns
        {
            "dnsmasq",
            "",
            69,
            true,
            1
        };

        Listener asks
        {
            "updraftd",
            "",
            51000,
            true,
            2
        };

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

        const Listener ssh
        {
            "sshd",
            "",
            22,
            false,
            1
        };

        const Listener tftp
        {
            "dnsmasq",
            "",
            69,
            true,
            1
        };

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

        SystemValuesFake shut;
        LinuxFirewall no(ufw(shut, "ufw allow 80/tcp\n").host(), {});

        UPDRAFT_COMPARE(is(no, item(Kind::Firewall)), std::string("failed no-rule: sshd (22/tcp)"));
        shut.tools.erase("ss -H -l -n -t -u -p");
        UPDRAFT_COMPARE(is(no, item(Kind::Firewall)), std::string("failed listeners-unknown"));

        SystemValuesFake fake;
        LinuxFirewall firewall(ufw(fake, "ufw allow 22/tcp\n").host(), {});

        UPDRAFT_COMPARE(is(firewall, item(Kind::Firewall)), std::string("differs"));

        const Json before = firewall.look(item(Kind::Firewall)).now;

        fake.on = { "ufw.service" }; // just installed: it starts with the system, and hasn't yet
        REQUIRE((firewall.apply(item(Kind::Firewall), before).ok && fake.was("ufw --force enable") &&
                 fake.was("systemctl enable --now --no-ask-password ufw.service")));
        fake.file("/etc/ufw/ufw.conf", "ENABLED=yes\n");
        UPDRAFT_COMPARE(is(firewall, item(Kind::Firewall)), std::string("in-place"));
        REQUIRE((firewall.restore(item(Kind::Firewall), before).ok && fake.was("ufw disable")));
    }

    void otherFirewallsOfLinux()
    {
        SystemValuesFake fake;

        fake.file("/usr/bin/firewall-offline-cmd").file("/usr/bin/systemctl").file("/usr/sbin/nft");
        fake.tools["nft list ruleset"] = SystemValuesFake::printed("");
        fake.tools["ss -H -l -n -t -u -p"] = SystemValuesFake::printed(kListening);
        fake.tools["firewall-offline-cmd --list-all"] = SystemValuesFake::printed(
            "public\n  target: default\n  icmp-block-inversion: no\n  interfaces: \n  services: cockpit ssh\n  ports: 8443/tcp\n  protocols: \n");
        fake.tools["firewall-offline-cmd --info-service=ssh"] =
            SystemValuesFake::printed("ssh\n  ports: 22/tcp\n  protocols: \n");

        LinuxFirewall firewall(fake.host(), {});

        thereAndBack(firewall, item(Kind::Firewall));
        fake.tools["firewall-offline-cmd --list-all"] =
            SystemValuesFake::printed("public\n  target: default\n  services: cockpit\n  ports: \n");
        UPDRAFT_COMPARE(is(firewall, item(Kind::Firewall)), std::string("failed no-rule: sshd (22/tcp)"));
        fake.file("/proc/net/ip_tables_names", "filter\n");
        UPDRAFT_COMPARE(is(firewall, item(Kind::Firewall)), std::string("elsewhere own-rules"));

        SystemValuesFake bare;
        LinuxFirewall none(bare.host(), {});

        UPDRAFT_COMPARE(is(none, item(Kind::Firewall)), std::string("impossible no-firewall"));
    }

    void theMacsFirewall()
    {
        SystemValuesFake fake;
        MacFirewall firewall(fake.host());
        fake.tools["socketfilterfw --getglobalstate"] =
            SystemValuesFake::printed("Firewall is disabled. (State = 0)\n");
        fake.tools["socketfilterfw --getblockall"] =
            SystemValuesFake::printed("Firewall has block all state set to disabled.\n");
        fake.tools["socketfilterfw --setglobalstate on"] =
            SystemValuesFake::printed("Firewall is enabled. (State = 1)\n");
        fake.tools["lsof -nP -iTCP -sTCP:LISTEN -F pcn"] = SystemValuesFake::printed("p1\nclaunchd\nf7\nn*:22\n");

        UPDRAFT_COMPARE(is(firewall, item(Kind::Firewall)), std::string("differs"));
        REQUIRE(firewall.apply(item(Kind::Firewall), Json()).ok);
        fake.tools["lsof -nP -iTCP -sTCP:LISTEN -F pcn"] =
            SystemValuesFake::printed("p500\ncupdraftfleetd\nf5\nn*:8460\n");
        fake.tools["ps -p 500 -o comm="] = SystemValuesFake::printed("/opt/bin/updraftfleetd\n");
        UPDRAFT_COMPARE(is(firewall, item(Kind::Firewall)), std::string("failed no-rule: updraftfleetd (8460/tcp)"));
        fake.tools["socketfilterfw --getappblocked /opt/bin/updraftfleetd"] =
            SystemValuesFake::printed("Incoming connection to the application is permitted\n");
        UPDRAFT_COMPARE(is(firewall, item(Kind::Firewall)), std::string("differs"));
        fake.tools["socketfilterfw --getblockall"] =
            SystemValuesFake::printed("Firewall has block all state set to enabled.\n");
        UPDRAFT_COMPARE(is(firewall, item(Kind::Firewall)), std::string("failed no-rule: updraftfleetd (8460/tcp)"));
        fake.file("/Library/Managed Preferences/com.apple.security.firewall.plist")
            .prefs["managed com.apple.security.firewall EnableFirewall"] = {};
        UPDRAFT_COMPARE(is(firewall, item(Kind::Firewall)), std::string("elsewhere managed"));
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

        WindowsFirewall firewall(api, {});

        const auto now = [&]
        {
            return is(firewall, item(Kind::Firewall));
        };

        UPDRAFT_COMPARE(now(), std::string("failed no-rule: svchost.exe (3389/tcp)"));
        rules.push_back({ "3389", "C:\\Windows\\system32\\svchost.exe", "termservice", true, false, 7 });
        UPDRAFT_COMPARE(now(), std::string("failed no-rule: sshd.exe (22/tcp)"));
        rules.push_back({ "22", "", "", true, false, 1 }); // for networks this one isn't
        UPDRAFT_COMPARE(now(), std::string("failed no-rule: sshd.exe (22/tcp)"));
        rules.back().profiles = 3;
        thereAndBack(firewall, item(Kind::Firewall));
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
        bool due = false;
        bool off = false;
        WindowsHost host;
        host.registry = uds::Registry::open(dir.path(), &why);

        REQUIRE_MESSAGE(host.registry, why);

        host.restartDue = [&]
        {
            return due;
        };

        host.wantRestart = [&]
        {
            due = true;
        };

        host.updatesOff = [&]
        {
            return off;
        };

        const std::string system = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System";
        const std::string au = "SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate\\AU";

        const auto dword = [](int n)
        {
            return Json().set("type", "dword").set("data", std::to_string(n));
        };

        WindowsScreenLock lock(host);

        thereAndBack(lock, item(Kind::ScreenLock, 5), "restart");
        due = false;
        host.put(system, "InactivityTimeoutSecs", dword(120));
        UPDRAFT_COMPARE(is(lock, item(Kind::ScreenLock, 5)), std::string("in-place")); // stricter stays
        host.put(system, "InactivityTimeoutSecs", dword(900));
        host.managed = true;

        WindowsScreenLock shared(host);

        REQUIRE(shared.look(item(Kind::ScreenLock, 5)).managed);
        host.put(system, "InactivityTimeoutSecs", dword(0));
        REQUIRE(!shared.look(item(Kind::ScreenLock, 5)).managed); // which is no limit at all

        WindowsUpdates updates(host);

        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("in-place")); // as Windows does by itself
        host.put(au, "NoAutoUpdate", dword(1));
        host.put(au, "Other", dword(7));
        thereAndBack(updates, item(Kind::Updates));
        REQUIRE((host.number(au, "NoAutoUpdate") == 1 && host.number(au, "Other") == 7));
        off = true;
        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("failed service-off"));

        SystemItem systemItem = item(Kind::Registry);
        systemItem.path = "SOFTWARE\\Example\\Deep";
        systemItem.key = "Mode";
        systemItem.type = "multi";
        systemItem.text = "a\nb";
        RegistryPart registry(host);

        thereAndBack(registry, systemItem);
        REQUIRE(!host.registry->keyExists("HKLM\\SOFTWARE\\Example\\Deep")); // the key went with it
        host.put(systemItem.path, systemItem.key, Json().set("type", "sz").set("data", "a\nb"));
        thereAndBack(registry, systemItem); // another type is another value
        systemItem.path = "SOFTWARE\\Policies\\Example";
        REQUIRE(!registry.look(systemItem).managed);
        host.put(systemItem.path, systemItem.key, Json().set("type", "sz").set("data", "theirs"));
        REQUIRE(registry.look(systemItem).managed);
    }

    void preferencesOfAMac()
    {
        SystemValuesFake fake;
        PreferencePart part(fake.host());
        SystemItem systemItem = item(Kind::Preference);
        systemItem.path = "com.example.app";
        systemItem.key = "Welcome";

        for (const auto& [type, value] : std::vector<std::pair<std::string, std::string>>
        {
            { "text", "Hello" },
            { "number", "-3" },
            { "yesno", "yes" },
            { "yesno", "no" }
        })
        {
            systemItem.type = type;
            systemItem.text = value;
            thereAndBack(part, systemItem);
            REQUIRE(fake.prefs.empty());
            fake.prefs["com.example.app Welcome"] = { "float", "0.5" };
            thereAndBack(part, systemItem);
            fake.prefs.clear();
        }

        fake.prefs["com.example.app Welcome"] = { "array", "(1, 2)" };
        UPDRAFT_COMPARE(is(part, systemItem), std::string("impossible other-kind"));
        fake.file("/Library/Managed Preferences/com.example.app.plist").prefs["managed com.example.app Welcome"] = {};
        UPDRAFT_COMPARE(is(part, systemItem), std::string("elsewhere managed"));

        SystemValuesFake systemValuesFake;
        systemValuesFake.prefs["com.apple.SoftwareUpdate AutomaticDownload"] = { "boolean", "0" };
        MacUpdates updates(systemValuesFake.host());

        thereAndBack(updates, item(Kind::Updates));
        REQUIRE(systemValuesFake.prefs.size() == 1);

        {
            // macOS 27 takes this one out again: that is nobody's change
            const Json before = updates.look(item(Kind::Updates)).now;

            systemValuesFake.prefs["com.apple.SoftwareUpdate AutomaticCheckEnabled"] = { "boolean", "0" };
            REQUIRE((updates.apply(item(Kind::Updates), updates.look(item(Kind::Updates)).now).ok &&
                     is(updates, item(Kind::Updates)) == "in-place"));

            const Json ours = updates.look(item(Kind::Updates)).now;

            systemValuesFake.prefs.erase("com.apple.SoftwareUpdate AutomaticCheckEnabled");
            UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("in-place"));
            REQUIRE((updates.same(updates.look(item(Kind::Updates)).now, ours) && !updates.same(before, ours)));
            REQUIRE(updates.restore(item(Kind::Updates), before).ok);
        }

        for (const char* words :
        {
            "Error: Could not find key '%2' in domain 'com.apple.SoftwareUpdate'.",
            "Error: Domain 'com.apple.SoftwareUpdate' not found."
        })
        {
            // macOS 27
            systemValuesFake.none = words;
            thereAndBack(updates, item(Kind::Updates));
        }

        systemValuesFake.none = "Error: Could not read '%1': Permission denied";
        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("unknown failed"));
        systemValuesFake.tools["defaults read-type /Library/Preferences/com.apple.SoftwareUpdate AutomaticDownload"] =
            Outcome{};
        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("unknown failed"));
    }

    void screenLockOfLinux()
    {
        SystemValuesFake none;
        LinuxScreenLock no(none.host());

        UPDRAFT_COMPARE(is(no, item(Kind::ScreenLock, 5)), std::string("impossible no-desktop"));

        SystemValuesFake fake;

        fake.file("/usr/bin/gnome-shell")
            .file("/usr/bin/dconf")
            .file("/usr/bin/plasmashell")
            .file("/etc/xdg/kscreenlockerrc", "# ours\n[Greeter]\nTheme=x\n\n[Daemon][$i]\nTimeout=30\nLockGrace=5\n");
        fake.tools["dconf update"] = SystemValuesFake::printed("");

        LinuxScreenLock lock(fake.host());
        const auto currentItem = item(Kind::ScreenLock, 5);
        const Json before = lock.look(currentItem).now;

        thereAndBack(lock, currentItem);
        REQUIRE((fake.read("/etc/dconf/profile/user") == "(none)" &&
                 Text::contains(fake.read("/etc/xdg/kscreenlockerrc"), "Timeout=30") && fake.was("dconf update")));
        REQUIRE(lock.apply(currentItem, before).ok);
        UPDRAFT_COMPARE(fake.read("/etc/dconf/profile/user"), std::string("user-db:user\nsystem-db:local\n"));
        UPDRAFT_COMPARE(
            fake.read("/etc/xdg/kscreenlockerrc"),
            std::string("# ours\n[Greeter]\nTheme=x\n\n[Daemon][$i]\nTimeout=5\nAutolock=true\nLockGrace=5\n"));
        UPDRAFT_COMPARE(is(lock, item(Kind::ScreenLock, 10)), std::string("in-place"));
        UPDRAFT_COMPARE(is(lock, item(Kind::ScreenLock, 3)), std::string("differs"));
        fake.file("/etc/dconf/db/local.d/99-admin",
                  "[org/gnome/desktop/session]\nidle-delay=uint32 0\n"); // it comes later and wins
        UPDRAFT_COMPARE(is(lock, currentItem), std::string("differs"));

        SystemValuesFake strict; // an administrator's own rule, stricter than ours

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

        UPDRAFT_COMPARE(is(theirs, currentItem), std::string("in-place"));

        SystemValuesFake usual; // nobody said anything: both lock after 5 minutes, and an hour doesn't make it later

        usual.file("/usr/bin/gnome-shell").file("/usr/bin/dconf").file("/usr/bin/plasmashell");
        usual.tools["dconf update"] = SystemValuesFake::printed("");

        LinuxScreenLock hour(usual.host());

        REQUIRE(hour.apply(item(Kind::ScreenLock, 60), hour.look(item(Kind::ScreenLock, 60)).now).ok);
        REQUIRE((Text::contains(usual.read("/etc/dconf/db/local.d/90-updraft-lock"), "idle-delay=uint32 300\n") &&
                 Text::contains(usual.read("/etc/xdg/kscreenlockerrc"), "Timeout=5\n")));
        UPDRAFT_COMPARE(is(hour, item(Kind::ScreenLock, 60)), std::string("in-place"));
    }

    void updatesOfLinux()
    {
        SystemValuesFake deb;

        deb.file("/usr/bin/apt-get");

        LinuxUpdates updates(deb.host());

        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("impossible needs-package: unattended-upgrades"));
        deb.file("/usr/bin/unattended-upgrade").on = { "apt-daily.timer" };
        deb.tools["apt-config dump APT::Periodic"] =
            SystemValuesFake::printed("APT::Periodic \"\";\nAPT::Periodic::Update-Package-Lists \"0\";\n");
        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("differs"));

        const Json before = updates.look(item(Kind::Updates)).now;

        REQUIRE(updates.apply(item(Kind::Updates), before).ok);
        deb.tools["apt-config dump APT::Periodic"] =
            SystemValuesFake::printed("APT::Periodic \"\";\n" + deb.read("/etc/apt/apt.conf.d/99updraft-upgrades"));
        UPDRAFT_COMPARE(is(updates, item(Kind::Updates)), std::string("in-place"));
        REQUIRE((updates.restore(item(Kind::Updates), before).ok &&
                 deb.on == std::set<std::string>{ "apt-daily.timer" } &&
                 deb.read("/etc/apt/apt.conf.d/99updraft-upgrades") == "(none)"));

        SystemValuesFake rhel;

        rhel.file("/usr/bin/dnf").file("/usr/bin/dnf-automatic");

        LinuxUpdates four(rhel.host());

        thereAndBack(four, item(Kind::Updates));

        SystemValuesFake fedora;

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
        WindowsHost host;
        host.managed = true;
        host.registry = uds::Registry::open(dir.path() + "", &why);
        const std::string key = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System";

        const auto set = [&](int n)
        {
            host.put(key, "InactivityTimeoutSecs", Json().set("type", "dword").set("data", std::to_string(n)));
        };

        std::int64_t now = 1000;

        const auto pass = [&](int minutes)
        {
            SystemKeeper keeper(SystemRecordFile::at(dir.path() + "/system.json"),
                                { { Kind::ScreenLock, std::make_shared<WindowsScreenLock>(host) } }, "windows");
            SystemKeeper::Wish wish;
            wish.items =
                *SystemItems::parse(Json().set("apply", "keep").set("screen_lock", std::to_string(minutes)), nullptr);

            return std::string(SystemState::word(keeper.pass(wish, now += 1800).states.at("screen_lock").is));
        };

        set(1800);
        UPDRAFT_COMPARE(pass(10), std::string("elsewhere"));
        set(0);
        UPDRAFT_COMPARE(pass(10), std::string("in-place"));
        UPDRAFT_COMPARE(pass(5), std::string("in-place")); // it was ours
        REQUIRE(host.number(key, "InactivityTimeoutSecs") == 300);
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
