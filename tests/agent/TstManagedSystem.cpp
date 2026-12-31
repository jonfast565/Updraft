// What systemd, launchd, the journal and /proc say, from recorded answers: made-up tools, so nothing here is started,
// stopped or ended but one process of the test's own.
#include "Heard.h"
#include "ManagedSystemFake.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/machine_care/LaunchdMachine.h"
#include "updraft/machine_care/SystemdMachine.h"
#include "updraft/manage/Limits.h"
#include "updraft/manage/ProcessTable.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <filesystem>
#include <thread>

using namespace updraft;
using namespace updraft::agent;
using namespace updraft::manage;
using base::Text;
using Outcome = base::Process::Outcome;

namespace
{

std::string unit(const std::string& id, const std::string& active, const std::string& sub, const std::string& file,
                 int pid, const std::string& run, const std::string& more = {})
{
    return "Id=" + id + "\nDescription=About " + id + "\nLoadState=loaded\nActiveState=" + active +
           "\nSubState=" + sub + "\nUnitFileState=" + file + "\nMainPID=" + std::to_string(pid) +
           "\nInvocationID=" + run + "\n" + more + "\n";
}

std::string journal(int second, int priority, const std::string& who, const std::string& text)
{
    return R"({"PRIORITY":")" + std::to_string(priority) + R"(","SYSLOG_IDENTIFIER":")" + who +
           R"(","_SYSTEMD_UNIT":")" + who + R"(.service","MESSAGE":")" + text + R"(","__REALTIME_TIMESTAMP":")" +
           std::to_string(second) + R"(000000","__CURSOR":"c)" + std::to_string(second) + "\"}\n";
}

}

class TstManagedSystem
{
public:
    void systemdsServicesAreListed()
    {
        ManagedSystemFake fake;

        fake.on("systemctl show --property=Version", { ManagedSystemFake::said("Version=257\n") });
        fake.on(
            "systemctl list-unit-files",
            {
                ManagedSystemFake::said(
                  "ssh.service enabled enabled\nsshd.service alias -\ngetty@.service enabled enabled\nold.service disabled enabled\n")
            });
        fake.on("systemctl list-units",
                {
                    ManagedSystemFake::said(
                      "getty@tty1.service loaded active running Getty\nself.service loaded active running X\n")
                });
        fake.on("systemctl show --property=Id",
                {
                    ManagedSystemFake::said(
                      unit("ssh.service", "active", "running", "enabled", 89, "a") +
                      unit("ssh.service", "active", "running", "enabled", 89, "a") +
                      unit("getty@tty1.service", "failed", "failed", "static", 0, "b") +
                      unit("old.service", "inactive", "dead", "disabled", 0, "") +
                      unit("self.service", "active", "running", "enabled", 77, "c") +
                      unit("once.service", "active", "exited", "enabled", 0, "d", "RefuseManualStop=yes\n") +
                      unit("systemd-journald.service", "active", "running", "static", 28, "e") +
                      "Id=gone.service\nLoadState=not-found\n\n")
                });

        SystemdMachine machine(fake.tools());
        const auto all = machine.services();

        REQUIRE((all.reason.empty() &&
                 all.items.size() == 6)); // the alias is the same service, and what is not there is none

        const auto at = [&](const char* name)
        {
            const auto hasName = [&](const Service& s)
            {
                return s.name == name;
            };

            return *std::ranges::find_if(all.items, hasName);
        };

        REQUIRE((at("ssh.service").state == ServiceState::Running && at("ssh.service").atStart == AtStart::On &&
                 at("ssh.service").pid == 89 && at("ssh.service").title == "About ssh.service"));
        REQUIRE((at("getty@tty1.service").state == ServiceState::Failed &&
                 at("getty@tty1.service").atStart == AtStart::Fixed));
        REQUIRE((at("old.service").state == ServiceState::Stopped && at("old.service").atStart == AtStart::Off));
        REQUIRE((at("once.service").state == ServiceState::Finished && at("once.service").fixed == "system-service"));
        UPDRAFT_COMPARE(at("systemd-journald.service").fixed,
                        std::string("system-service")); // systemd itself would let it go
        UPDRAFT_COMPARE(at("self.service").fixed, std::string("own-service"));

        const auto matches = [](const std::string& l)
        {
            return Text::contains(l, "getty@.service");
        };

        REQUIRE(std::ranges::none_of(fake.asked,
                                     matches)); // a template fails the whole question

        ManagedSystemFake other;

        UPDRAFT_COMPARE(SystemdMachine(other.tools()).services().reason, std::string("unsupported"));
    }

    void namesThatAreNoneAreNotPassedOn()
    {
        for (const char* bad :
        {
            "", ".service", "-H.service", "ssh", "ssh.socket", "a b.service", "a;b.service", "getty@.service",
            "../x.service", "*.service"
        })
        {
            REQUIRE_MESSAGE(!SystemdMachine::validName(bad), bad);
        }

        for (const char* good : { "ssh.service", "getty@tty1.service", "dev-disk\\x2d1.service", "a:b_c.d-e.service" })
        {
            REQUIRE_MESSAGE(SystemdMachine::validName(good), good);
        }

        ManagedSystemFake fake;

        UPDRAFT_COMPARE(SystemdMachine(fake.tools()).act(ServiceOp::Stop, "--all"), std::string("no-service"));
        REQUIRE(fake.asked.empty());
    }

    // What is said is what became of it.
    void whatBecameOfAServiceIsSaid()
    {
        const auto up = [](const std::string& run)
        {
            return ManagedSystemFake::said(unit("a.service", "active", "running", "enabled", 9, run));
        };

        const auto down = ManagedSystemFake::said(unit("a.service", "inactive", "dead", "enabled", 0, "1"));
        const auto busy = ManagedSystemFake::said(unit("a.service", "deactivating", "stop", "enabled", 9, "1"));

        const auto act = [](ServiceOp op, std::deque<Outcome> looks, const Outcome& told = ManagedSystemFake::said(""))
        {
            ManagedSystemFake fake;

            fake.on("systemctl show", std::move(looks));
            fake.on("systemctl", { told });
            return SystemdMachine(fake.tools()).act(op, "a.service");
        };

        UPDRAFT_COMPARE(act(ServiceOp::Stop, { up("1"), busy, busy, down }), std::string());
        UPDRAFT_COMPARE(act(ServiceOp::Stop, { up("1"), down, up("2") }), std::string("comes-back"));
        UPDRAFT_COMPARE(act(ServiceOp::Stop, { up("1"), busy }), std::string("busy"));
        UPDRAFT_COMPARE(act(ServiceOp::Start, { down, up("2") }), std::string());
        UPDRAFT_COMPARE(
            act(ServiceOp::Start,
                { down, up("2"), ManagedSystemFake::said(unit("a.service", "failed", "failed", "enabled", 0, "2")) }),
            std::string("did-not-stay"));
        UPDRAFT_COMPARE(act(ServiceOp::Restart, { up("1"), up("1"), up("2") }), std::string());
        UPDRAFT_COMPARE(act(ServiceOp::Restart, { up("1") }),
                        std::string("busy")); // it runs, but it never started again
        UPDRAFT_COMPARE(
            act(ServiceOp::Disable,
                { up("1"), ManagedSystemFake::said(unit("a.service", "active", "running", "disabled", 9, "1")) }),
            std::string());
        UPDRAFT_COMPARE(act(ServiceOp::Disable, { up("1") }), std::string("not-changed"));
        UPDRAFT_COMPARE(act(ServiceOp::Enable,
                            { ManagedSystemFake::said(unit("a.service", "active", "running", "static", 9, "1")) }),
                        std::string("start-fixed"));
        UPDRAFT_COMPARE(
            act(ServiceOp::Stop, { up("1") }, ManagedSystemFake::said("Failed to stop a.service: Access denied", 1)),
            std::string("permission"));
    }

    // By another name it is still the agent.
    void theAgentDoesNotStopItself()
    {
        ManagedSystemFake fake;

        fake.on("systemctl show",
                { ManagedSystemFake::said(unit("updraftd.service", "active", "running", "enabled", 5, "1")) });
        UPDRAFT_COMPARE(SystemdMachine(fake.tools()).act(ServiceOp::Restart, "alias.service"),
                        std::string("own-service"));
        REQUIRE(!fake.wasAsked("systemctl restart"));
    }

    void theJournalIsReadFromItsEnd()
    {
        ManagedSystemFake fake;

        fake.on(
            "journalctl -q --no-pager -o json --output-fields=MESSAGE,PRIORITY,SYSLOG_IDENTIFIER,_COMM,_SYSTEMD_UNIT -p 6 -r --since=@",
            {
                ManagedSystemFake::said(journal(30, 3, "sshd", "Failed c") + journal(20, 6, "cron", "failed b") +
                                        journal(10, 6, "sshd", "failed a"))
            });
        fake.on(
            "journalctl -q --no-pager -o json --output-fields=MESSAGE,PRIORITY,SYSLOG_IDENTIFIER,_COMM,_SYSTEMD_UNIT -p 6 -f --no-tail --after-cursor=c30",
            { ManagedSystemFake::said(journal(40, 6, "sshd", "failed d") + journal(41, 6, "sshd", "fine")) });

        Heard heard;
        const std::string why =
            SystemdMachine(fake.tools()).log({ 60, LogLevel::Info, "SSHD.service", "FAILED", 200, true }, heard.sink());

        UPDRAFT_COMPARE(why, std::string("log-ended")); // it was to go on, and did not
        REQUIRE((heard.past == std::vector<std::string>{ "" } && heard.before == 2 && heard.lines.size() == 3));
        REQUIRE((heard.lines[0].text == "failed a" && heard.lines[1].text == "Failed c" &&
                 heard.lines[2].text == "failed d"));
        REQUIRE((heard.lines[0].ms == 10000 && heard.lines[1].level == LogLevel::Error));

        const auto matches = [](const std::string& l)
        {
            return Text::contains(Text::lower(l), "failed") || Text::contains(l, "SSHD");
        };

        REQUIRE(std::ranges::none_of(fake.asked,
                                     matches)); // no program sees what is looked for
    }

    void moreThanCanBeShownIsCutAtTheOldEnd()
    {
        std::string all;

        for (int i = 5000; i > 0; --i)
        {
            all += journal(i, 6, "app", "line");
        }

        ManagedSystemFake fake;

        fake.on("journalctl", { ManagedSystemFake::said(all) });

        Heard heard;

        UPDRAFT_COMPARE(SystemdMachine(fake.tools()).log({ 60, LogLevel::Info, {}, {}, 2000, false }, heard.sink()),
                        std::string());
        REQUIRE((heard.past == std::vector<std::string>{ Machine::kCut } && heard.lines.size() == std::size_t(2000)));
        REQUIRE((heard.lines.back().ms == 5000000 && heard.lines.front().ms == 3001000));
    }

    void aSearchEndedByHandKeepsWhatItFound()
    {
        ManagedSystemFake fake;

        fake.on("journalctl",
        {
            ManagedSystemFake::said(journal(30, 3, "a", "three") + journal(20, 3, "a", "two") +
                                    journal(10, 3, "a", "one"))
        });

        Heard heard;
        heard.enoughAt = 2;

        UPDRAFT_COMPARE(SystemdMachine(fake.tools()).log({ 60, LogLevel::Error, {}, {}, 200, false }, heard.sink()),
                        std::string());
        REQUIRE(heard.past == std::vector<std::string>{ Machine::kEarly });
        REQUIRE((heard.reached == std::vector<std::int64_t>{ 30000, 20000 } && heard.lines.size() == 2 &&
                 heard.lines[0].text == "two"));

        ManagedSystemFake mac;

        mac.on(
            "log show",
            {
                ManagedSystemFake::said(
                  R"({"timestamp":"2026-12-25 15:19:59.956007-0500","messageType":"Error","eventMessage":"newest","processImagePath":"/x","subsystem":""})"
                  "\n")
            });

        Heard otherHeard;
        otherHeard.enoughAt = 1; // after the first slice

        UPDRAFT_COMPARE(LaunchdMachine(mac.tools()).log({ 60, LogLevel::Error, {}, {}, 200, false }, otherHeard.sink()),
                        std::string());
        REQUIRE((otherHeard.past == std::vector<std::string>{ Machine::kEarly } && otherHeard.lines.size() == 1 &&
                 otherHeard.reached.size() == 1));
    }

    void whatIsNoTextIsStillRead()
    {
        const auto entry = SystemdMachine::entry(
            R"({"PRIORITY":"6","MESSAGE":[104,105,255,10,27],"_COMM":"x","__REALTIME_TIMESTAMP":"1000"})");

        REQUIRE((entry && entry->line.source == "x"));

        const std::string text = Limits::tidy(entry->line).text;

        REQUIRE((text.starts_with("hi") && Text::sanitizeUtf8(text) == text && text.find('\x1b') == std::string::npos));
        REQUIRE(!SystemdMachine::entry(R"({"PRIORITY":"6","MESSAGE":null})"));
        REQUIRE(!SystemdMachine::entry("-- No entries --"));
    }

    void launchdsServicesAreListed()
    {
        ManagedSystemFake fake;

        fake.on(
            "launchctl print system",
            {
                ManagedSystemFake::said(
                  "system = {\n\ttype = system\n\tservices = {\n\t\t       0      - \tcom.example.idle\n\t\t     868      - \torg.example.up\n\t\t   40257   (pe) \tcom.apple.thing\n\t\t      77      - \tcom.updraft.agent\n\t}\n\tother = {\n\t\t 5 - \tnot.one\n\t}\n}\n")
            });
        fake.on(
            "launchctl print-disabled system",
            {
                ManagedSystemFake::said(
                  "\tdisabled services = {\n\t\t\"com.example.idle\" => disabled\n\t\t\"org.example.off\" => disabled\n\t\t\"org.example.up\" => enabled\n\t}\n")
            });

        const auto all = LaunchdMachine(fake.tools()).services();

        const auto at = [&](const char* name)
        {
            const auto hasName = [&](const Service& s)
            {
                return s.name == name;
            };

            return *std::ranges::find_if(all.items, hasName);
        };

        REQUIRE((all.reason.empty() && all.items.size() == 5));
        REQUIRE((at("org.example.up").state == ServiceState::Running && at("org.example.up").pid == 868 &&
                 at("org.example.up").atStart == AtStart::On && at("org.example.up").fixed.empty()));
        REQUIRE((at("com.example.idle").state == ServiceState::Stopped &&
                 at("com.example.idle").atStart == AtStart::Off && at("org.example.off").atStart == AtStart::Off));
        REQUIRE((at("com.apple.thing").fixed == "system-service" && at("com.updraft.agent").fixed == "own-service"));
        UPDRAFT_COMPARE(LaunchdMachine(fake.tools()).act(ServiceOp::Stop, "com.apple.thing"),
                        std::string("system-service"));
        UPDRAFT_COMPARE(LaunchdMachine(fake.tools()).act(ServiceOp::Stop, "not.there"), std::string("no-service"));
        REQUIRE(!fake.wasAsked("launchctl kill"));
    }

    // launchd as it is: a service with KeepAlive comes back after a signal, one that is disabled can't be loaded, one
    // that isn't loaded can't be started.
    struct Launchd
    {
        test::TempDir dir;
        bool loaded = true;
        bool disabled = false;
        bool up = true;
        int pid = 500;
        std::vector<std::string> told;

        SystemTools tools()
        {
            SystemTools systemTools;

            systemTools.run = [this](const std::string& p, const std::vector<std::string>& a)
            {
                return p == "/usr/bin/plutil" ? label(a.back()) : launchctl(a);
            };

            systemTools.pause = [](std::chrono::milliseconds) {};

            systemTools.processes = []
            {
                return std::vector<manage::Process>();
            };

            return systemTools;
        }

        static Outcome label(const std::string& file)
        {
            return ManagedSystemFake::said(file.ends_with("/a.plist") ? "org.example.other\n" : "org.example.up\n");
        }

        Outcome launchctl(const std::vector<std::string>& a)
        {
            const std::string& what = a[0];

            if (what == "print" && a[1] == "system")
            {
                return ManagedSystemFake::said(
                    "\tservices = {\n" +
                    (loaded ? "\t\t " + std::to_string(up ? pid : 0) + " - \torg.example.up\n" : std::string()) +
                    "\t}\n");
            }

            if (what == "print-disabled")
            {
                return ManagedSystemFake::said(std::string("\t\t\"org.example.up\" => ") +
                                               (disabled ? "disabled\n" : "enabled\n"));
            }

            if (what == "print")
            {
                return ManagedSystemFake::said("", loaded ? 0 : 113);
            }

            told.push_back(Text::join(a, " "));

            if (what == "enable" || what == "disable")
            {
                disabled = what == "disable";
            }
            else if (what == "bootstrap")
            {
                if (loaded || disabled)
                {
                    return ManagedSystemFake::said("Bootstrap failed: 5: Input/output error", 5);
                }

                loaded = up = true;
                ++pid;
            }
            else if (!loaded)
            {
                return ManagedSystemFake::said("Could not find service", 113);
            }
            else if (what == "bootout")
            {
                loaded = up = false;
                return ManagedSystemFake::said("", 36);
            }
            else if (what == "kill" || a[1] == "-k")
            {
                ++pid;
            }

            return ManagedSystemFake::said("");
        }
    };

    void aServiceLaunchdKeepsAliveStaysOff()
    {
        Launchd launchd;

        for (const char* f : { "a.plist", "z.plist", "notes.txt" })
        {
            REQUIRE(base::Fs::writeFileAtomic(launchd.dir.filePath(f), "x"));
        }

        LaunchdMachine machine(launchd.tools());
        machine.daemons = launchd.dir.path();

        const auto act = [&](ServiceOp op)
        {
            return machine.act(op, "org.example.up");
        };

        UPDRAFT_COMPARE(act(ServiceOp::Stop), std::string("comes-back")); // it is still to start: said, not hidden
        REQUIRE((act(ServiceOp::Disable).empty() && act(ServiceOp::Stop).empty() && !launchd.up));
        UPDRAFT_COMPARE(act(ServiceOp::Start), std::string("failed")); // launchd starts nothing that is disabled
        launchd.told.clear();
        REQUIRE((act(ServiceOp::Enable).empty() && launchd.up));
        REQUIRE(launchd.told == std::vector<std::string>
        {
            "enable system/org.example.up", "bootstrap system " + launchd.dir.path() + "/z.plist"
        });
        REQUIRE((act(ServiceOp::Start).empty() && act(ServiceOp::Restart).empty()));
    }

    void aMacsLogIsReadInSlices()
    {
        const auto line = [](const char* time, const char* type, const char* text)
        {
            return std::string(R"({"timestamp":"2026-12-25 )") + time + R"(.956007-0500","messageType":")" + type +
                   R"(","eventMessage":")" + text +
                   R"(","processImagePath":"\/usr\/libexec\/logd","subsystem":"com.example"})" + "\n";
        };

        ManagedSystemFake fake;
        const auto tail = ManagedSystemFake::said("{\"count\":1,\"finished\":1}\n");

        fake.on("log show",
                {
                    ManagedSystemFake::said(line("15:19:59", "Default", "newest")),
                    ManagedSystemFake::said(line("15:10:00", "Error", "older") + line("15:11:00", "Default", "old")),
                    tail
                });
        fake.on("log stream",
                { ManagedSystemFake::said("Filtering the log data\n" + line("15:20:10", "Fault", "live")) });

        Heard heard;

        LaunchdMachine(fake.tools()).log({ 60, LogLevel::Info, "com.example", {}, 200, true }, heard.sink());
        REQUIRE_MESSAGE(heard.lines.size() == 4, heard.lines.size());
        REQUIRE((heard.lines[0].text == "older" && heard.lines[1].text == "old" && heard.lines[2].text == "newest" &&
                 heard.lines[3].text == "live" && heard.before == 3));
        REQUIRE((heard.lines[0].source == "logd" && heard.lines[0].level == LogLevel::Error &&
                 heard.lines[2].level == LogLevel::Info && heard.lines[2].ms == 1798229999956));
        REQUIRE(heard.past == std::vector<std::string>{ "" });
        REQUIRE((heard.reached.size() > 3 && std::is_sorted(heard.reached.rbegin(), heard.reached.rend()) &&
                 heard.reached.front() - heard.reached.back() == 59 * 60 * 1000));
    }

    void procIsRead()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("/proc is Linux's");
#endif

        test::TempDir dir;

        const auto put = [&](const std::string& file, const std::string& text)
        {
            const std::string path = dir.filePath("proc/" + file);

            std::filesystem::create_directories(base::Fs::path(path).parent_path());
            REQUIRE(base::Fs::writeFileAtomic(path, text));
        };

        const std::string rest = " 42 42 0 -1 4194560 7661 59179 0 1 21 16 57 24 20 0 1 0 5555 23724032 10 0";

        put("42/stat", "42 (a) b (c)) S 1" + rest);
        put("42/status", "Name:\ta\nUid:\t4242424\t0\t0\t0\n");
        put("42/cmdline", std::string("prog\0--x\0y z\0", 13));
        put("43/stat", "43 (kworker/0:1) I 2" + rest);
        put("44/stat", "44 (dead) Z 1" + rest);
        put("77/stat", "77 (updraftd) S 1" + rest);
        put("self/stat", "no");

        auto all = manage::ProcessTable::fromProc(dir.path(), 100, 4096, 77);

        const auto byPid = [](const auto& a, const auto& b)
        {
            return a.pid < b.pid;
        };

        std::ranges::sort(all, byPid);
        UPDRAFT_COMPARE(all.size(), std::size_t(3));

        const auto& one = all[0];

        REQUIRE((one.pid == 42 && one.parent == 1 && one.name == "a) b (c)" && one.command == "prog --x y z" &&
                 one.user == "4242424" && one.started == 5555 && one.cpuMs == 370 && one.memory == 40960 &&
                 one.fixed.empty()));
        REQUIRE((all[1].fixed == "system-process" && all[2].fixed == "own-process"));
    }

    // One of the test's own, and no other: with another start it is not touched.
    void aProcessOfOnesOwnIsEnded()
    {
#ifndef _WIN32
        std::atomic<std::int64_t> pid{ 0 };
        Outcome ended;

        const auto work = [&]
        {
            base::Process::Options options;
            options.timeoutMs = 60000;

            options.onStarted = [&](std::int64_t id)
            {
                pid = id;
            };

            ended = base::Process::run("/bin/sleep", { "50" }, options);
        };

        std::thread runs(work);

        while (!pid)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        std::optional<manage::Process> mine;

        for (const auto& p : manage::ProcessTable::list())
        {
            if (p.pid == std::uint64_t(pid))
            {
                mine = p;
            }
        }

        const std::string other = mine ? manage::ProcessTable::end(mine->pid, mine->started + 1, true) : "";
        const std::string own = mine ? manage::ProcessTable::end(mine->pid, mine->started, false) : "";

        if (!mine || own != "")
        {
            manage::ProcessTable::end(std::uint64_t(pid), 0, true);
        }

        runs.join();
        REQUIRE(mine);
        REQUIRE_MESSAGE(
            (mine->name == "sleep" && mine->command == "/bin/sleep 50" && !mine->user.empty() && mine->memory > 0),
            (mine->name + " | " + mine->command));
        UPDRAFT_COMPARE(other, std::string("gone"));
        UPDRAFT_COMPARE(own, std::string());
        REQUIRE(ended.crashed);
        REQUIRE(!manage::ProcessTable::end(1, 0, true)
                     .empty()); // refused: on Linux it started at 0, elsewhere no process did
        UPDRAFT_COMPARE(manage::ProcessTable::end(mine->pid, mine->started, true), std::string("gone"));
#endif
    }

    void onlyOnesOwnProgramsAreListed()
    {
        const auto otherOne = [](std::uint64_t pid, const char* user, const char* name)
        {
            manage::Process one;
            one.pid = pid;
            one.user = user;
            one.name = name;

            return one;
        };

        const auto own = manage::ProcessTable::ownOf(
        {
            otherOne(1, "root", "launchd"), otherOne(7, "kim", "updraft"), otherOne(8, "kim", "Editor"),
            otherOne(9, "lee", "Editor"), otherOne(10, "kim", "loginwindow"), otherOne(11, "", "ghost")
        },
                                                     7);

        UPDRAFT_COMPARE(own.size(), std::size_t(3));
        REQUIRE((own[0].fixed == "own-process" && own[1].fixed.empty() && own[2].fixed == "session-process"));
        REQUIRE(manage::ProcessTable::ownOf({ otherOne(1, "root", "launchd") }, 7)
                    .empty()); // not known whose it is: nothing

        if (!manage::ProcessTable::forPerson())
        {
            return;
        }

        const auto all = manage::ProcessTable::own();

        const auto hasUser = [&](const auto& one)
        {
            return one.user == all[0].user;
        };

        REQUIRE((!all.empty() && std::ranges::all_of(all, hasUser)));
        UPDRAFT_COMPARE(manage::ProcessTable::endOwn(1, 0, true),
                        std::string("gone")); // somebody else's is not even known
    }
};

UPDRAFT_CASE(TstManagedSystem, systemdsServicesAreListed)
UPDRAFT_CASE(TstManagedSystem, namesThatAreNoneAreNotPassedOn)
UPDRAFT_CASE(TstManagedSystem, whatBecameOfAServiceIsSaid)
UPDRAFT_CASE(TstManagedSystem, theAgentDoesNotStopItself)
UPDRAFT_CASE(TstManagedSystem, theJournalIsReadFromItsEnd)
UPDRAFT_CASE(TstManagedSystem, moreThanCanBeShownIsCutAtTheOldEnd)
UPDRAFT_CASE(TstManagedSystem, whatIsNoTextIsStillRead)
UPDRAFT_CASE(TstManagedSystem, launchdsServicesAreListed)
UPDRAFT_CASE(TstManagedSystem, aServiceLaunchdKeepsAliveStaysOff)
UPDRAFT_CASE(TstManagedSystem, aMacsLogIsReadInSlices)
UPDRAFT_CASE(TstManagedSystem, aSearchEndedByHandKeepsWhatItFound)
UPDRAFT_CASE(TstManagedSystem, procIsRead)
UPDRAFT_CASE(TstManagedSystem, aProcessOfOnesOwnIsEnded)
UPDRAFT_CASE(TstManagedSystem, onlyOnesOwnProgramsAreListed)
