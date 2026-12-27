// What systemd, launchd, the journal and /proc say, from recorded answers: made-up tools, so nothing here is started, stopped or
// ended but one process of the test's own.
#include "updraft/agent/LaunchdMachine.h"
#include "updraft/manage/ProcessTable.h"
#include "updraft/agent/SystemdMachine.h"
#include "updraft/base/Text.h"

#include "Files.h"
#include "Test.h"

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

Outcome said(const std::string& text, int code = 0)
{
    Outcome o;
    o.started = true;
    o.exitCode = code;
    o.output = text;
    return o;
}

// Answers by how a command line begins; several answers to the same are given in turn, the last one again and again.
struct Fake
{
    std::vector<std::pair<std::string, std::deque<Outcome>>> answers;
    std::vector<std::string> asked;
    std::vector<manage::Process> processes;

    void on(const std::string& begins, std::deque<Outcome> o) { answers.emplace_back(begins, std::move(o)); }

    Outcome answer(const std::string& program, const std::vector<std::string>& args)
    {
        const std::string line = program.substr(program.rfind('/') + 1) + ' ' + Text::join(args, " ");
        asked.push_back(line);

        for (auto& [begins, all] : answers)
        {
            if (!line.starts_with(begins))
            {
                continue;
            }

            const Outcome o = all.front();

            if (all.size() > 1)
            {
                all.pop_front();
            }

            return o;
        }

        return said("", 1);
    }

    SystemTools tools()
    {
        SystemTools t;
        t.run = [this](const std::string& p, const std::vector<std::string>& a)
        {
            return answer(p, a);
        };

        t.stream = [this](const std::string& p, const std::vector<std::string>& a, const SystemTools::Line& line,
                          const std::function<void()>& quiet, const std::function<bool()>& stop)
        {
            Outcome o = answer(p, a);

            for (const std::string& l : Text::split(o.output, '\n'))
            {
                if (stop())
                {
                    o.cancelled = true;
                    break;
                }

                if (!l.empty())
                {
                    line(l);
                }
            }

            quiet();
            return o;
        };

        t.pause = [](std::chrono::milliseconds) {};
        t.processes = [this]
        {
            return processes;
        };

        t.end = [](std::uint64_t, std::uint64_t, bool)
        {
            return std::string();
        };

        t.self = 77;
        return t;
    }

    bool wasAsked(const std::string& begins) const
    {
        return std::any_of(asked.begin(), asked.end(),
                           [&](const std::string& l)
                           {
                               return l.starts_with(begins);
                           });
    }
};

std::string unit(const std::string& id, const std::string& active, const std::string& sub, const std::string& file,
                 int pid, const std::string& run, const std::string& more = {})
{
    return "Id=" + id + "\nDescription=About " + id + "\nLoadState=loaded\nActiveState=" + active +
           "\nSubState=" + sub + "\nUnitFileState=" + file + "\nMainPID=" + std::to_string(pid) +
           "\nInvocationID=" + run + "\n" + more + "\n";
}

struct Heard
{
    std::vector<LogLine> lines;
    std::vector<std::string> past;
    std::size_t before = 0;
    std::atomic<bool> stop{ false };
    std::vector<std::int64_t> reached;
    std::size_t enoughAt = 0; // told so after that many reports of how far it is; 0 = never

    Machine::Sink sink()
    {
        return
        {
            [this](LogLine l)
            {
                lines.push_back(std::move(l));
            },
            [] {},
            [this](const std::string& code)
            {
                past.push_back(code);
                before = lines.size();
            },
            [this]
            {
                return stop.load();
            },
            [this]
            {
                return enoughAt > 0 && reached.size() >= enoughAt;
            },
            [this](std::int64_t ms)
            {
                reached.push_back(ms);
            }
        };
    }
};

std::string journal(int second, int priority, const std::string& who, const std::string& text)
{
    return R"({"PRIORITY":")" + std::to_string(priority) + R"(","SYSLOG_IDENTIFIER":")" + who +
           R"(","_SYSTEMD_UNIT":")" + who + R"(.service","MESSAGE":")" + text + R"(","__REALTIME_TIMESTAMP":")" +
           std::to_string(second) + R"(000000","__CURSOR":"c)" + std::to_string(second) + "\"}\n";
}

} // namespace

class TstManagedSystem
{
public:
    void systemdsServicesAreListed()
    {
        Fake f;
        f.on("systemctl show --property=Version", { said("Version=257\n") });
        f.on(
            "systemctl list-unit-files",
            {
                said(
                  "ssh.service enabled enabled\nsshd.service alias -\ngetty@.service enabled enabled\nold.service disabled enabled\n")
            });
        f.on("systemctl list-units",
             { said("getty@tty1.service loaded active running Getty\nself.service loaded active running X\n") });
        f.on("systemctl show --property=Id",
             {
                 said(unit("ssh.service", "active", "running", "enabled", 89, "a") +
                      unit("ssh.service", "active", "running", "enabled", 89, "a") +
                      unit("getty@tty1.service", "failed", "failed", "static", 0, "b") +
                      unit("old.service", "inactive", "dead", "disabled", 0, "") +
                      unit("self.service", "active", "running", "enabled", 77, "c") +
                      unit("once.service", "active", "exited", "enabled", 0, "d", "RefuseManualStop=yes\n") +
                      unit("systemd-journald.service", "active", "running", "static", 28, "e") +
                      "Id=gone.service\nLoadState=not-found\n\n")
             });
        SystemdMachine m(f.tools());
        const auto all = m.services();
        REQUIRE((all.reason.empty() &&
                 all.items.size() == 6)); // the alias is the same service, and what is not there is none
        const auto at = [&](const char* name)
        {
            return *std::find_if(all.items.begin(), all.items.end(),
                                 [&](const Service& s)
                                 {
                                     return s.name == name;
                                 });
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
        REQUIRE(std::none_of(f.asked.begin(), f.asked.end(),
                             [](const std::string& l)
                             {
                                 return Text::contains(l, "getty@.service");
                             })); // a template fails the whole question
        Fake other;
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

        Fake f;
        UPDRAFT_COMPARE(SystemdMachine(f.tools()).act(ServiceOp::Stop, "--all"), std::string("no-service"));
        REQUIRE(f.asked.empty());
    }

    // What is said is what became of it.
    void whatBecameOfAServiceIsSaid()
    {
        const auto up = [](const std::string& run)
        {
            return said(unit("a.service", "active", "running", "enabled", 9, run));
        };

        const auto down = said(unit("a.service", "inactive", "dead", "enabled", 0, "1")),
                   busy = said(unit("a.service", "deactivating", "stop", "enabled", 9, "1"));
        const auto act = [](ServiceOp op, std::deque<Outcome> looks, const Outcome& told = said(""))
        {
            Fake f;
            f.on("systemctl show", std::move(looks));
            f.on("systemctl", { told });
            return SystemdMachine(f.tools()).act(op, "a.service");
        };

        UPDRAFT_COMPARE(act(ServiceOp::Stop, { up("1"), busy, busy, down }), std::string());
        UPDRAFT_COMPARE(act(ServiceOp::Stop, { up("1"), down, up("2") }), std::string("comes-back"));
        UPDRAFT_COMPARE(act(ServiceOp::Stop, { up("1"), busy }), std::string("busy"));
        UPDRAFT_COMPARE(act(ServiceOp::Start, { down, up("2") }), std::string());
        UPDRAFT_COMPARE(
            act(ServiceOp::Start, { down, up("2"), said(unit("a.service", "failed", "failed", "enabled", 0, "2")) }),
            std::string("did-not-stay"));
        UPDRAFT_COMPARE(act(ServiceOp::Restart, { up("1"), up("1"), up("2") }), std::string());
        UPDRAFT_COMPARE(act(ServiceOp::Restart, { up("1") }),
                        std::string("busy")); // it runs, but it never started again
        UPDRAFT_COMPARE(
            act(ServiceOp::Disable, { up("1"), said(unit("a.service", "active", "running", "disabled", 9, "1")) }),
            std::string());
        UPDRAFT_COMPARE(act(ServiceOp::Disable, { up("1") }), std::string("not-changed"));
        UPDRAFT_COMPARE(act(ServiceOp::Enable, { said(unit("a.service", "active", "running", "static", 9, "1")) }),
                        std::string("start-fixed"));
        UPDRAFT_COMPARE(act(ServiceOp::Stop, { up("1") }, said("Failed to stop a.service: Access denied", 1)),
                        std::string("permission"));
    }

    // By another name it is still the agent.
    void theAgentDoesNotStopItself()
    {
        Fake f;
        f.on("systemctl show", { said(unit("updraftd.service", "active", "running", "enabled", 5, "1")) });
        UPDRAFT_COMPARE(SystemdMachine(f.tools()).act(ServiceOp::Restart, "alias.service"), std::string("own-service"));
        REQUIRE(!f.wasAsked("systemctl restart"));
    }

    void theJournalIsReadFromItsEnd()
    {
        Fake f;
        f.on(
            "journalctl -q --no-pager -o json --output-fields=MESSAGE,PRIORITY,SYSLOG_IDENTIFIER,_COMM,_SYSTEMD_UNIT -p 6 -r --since=@",
            {
                said(journal(30, 3, "sshd", "Failed c") + journal(20, 6, "cron", "failed b") +
                     journal(10, 6, "sshd", "failed a"))
            });
        f.on(
            "journalctl -q --no-pager -o json --output-fields=MESSAGE,PRIORITY,SYSLOG_IDENTIFIER,_COMM,_SYSTEMD_UNIT -p 6 -f --no-tail --after-cursor=c30",
            { said(journal(40, 6, "sshd", "failed d") + journal(41, 6, "sshd", "fine")) });
        Heard h;
        const std::string why =
            SystemdMachine(f.tools()).log({ 60, LogLevel::Info, "SSHD.service", "FAILED", 200, true }, h.sink());
        UPDRAFT_COMPARE(why, std::string("log-ended")); // it was to go on, and did not
        REQUIRE((h.past == std::vector<std::string>{ "" } && h.before == 2 && h.lines.size() == 3));
        REQUIRE((h.lines[0].text == "failed a" && h.lines[1].text == "Failed c" && h.lines[2].text == "failed d"));
        REQUIRE((h.lines[0].ms == 10000 && h.lines[1].level == LogLevel::Error));
        REQUIRE(std::none_of(f.asked.begin(), f.asked.end(),
                             [](const std::string& l)
                             {
                                 return Text::contains(Text::lower(l), "failed") || Text::contains(l, "SSHD");
                             })); // no program sees what is looked for
    }

    void moreThanCanBeShownIsCutAtTheOldEnd()
    {
        std::string all;

        for (int i = 5000; i > 0; --i)
        {
            all += journal(i, 6, "app", "line");
        }

        Fake f;
        f.on("journalctl", { said(all) });
        Heard h;
        UPDRAFT_COMPARE(SystemdMachine(f.tools()).log({ 60, LogLevel::Info, {}, {}, 2000, false }, h.sink()),
                        std::string());
        REQUIRE((h.past == std::vector<std::string>{ Machine::kCut } && h.lines.size() == std::size_t(2000)));
        REQUIRE((h.lines.back().ms == 5000000 && h.lines.front().ms == 3001000));
    }

    void aSearchEndedByHandKeepsWhatItFound()
    {
        Fake f;
        f.on("journalctl",
             { said(journal(30, 3, "a", "three") + journal(20, 3, "a", "two") + journal(10, 3, "a", "one")) });
        Heard h;
        h.enoughAt = 2;
        UPDRAFT_COMPARE(SystemdMachine(f.tools()).log({ 60, LogLevel::Error, {}, {}, 200, false }, h.sink()),
                        std::string());
        REQUIRE(h.past == std::vector<std::string>{ Machine::kEarly });
        REQUIRE((h.reached == std::vector<std::int64_t>{ 30000, 20000 } && h.lines.size() == 2 &&
                 h.lines[0].text == "two"));

        Fake mac;
        mac.on(
            "log show",
            {
                said(
                  R"({"timestamp":"2026-12-25 15:19:59.956007-0500","messageType":"Error","eventMessage":"newest","processImagePath":"/x","subsystem":""})"
                  "\n")
            });
        Heard m;
        m.enoughAt = 1; // after the first slice
        UPDRAFT_COMPARE(LaunchdMachine(mac.tools()).log({ 60, LogLevel::Error, {}, {}, 200, false }, m.sink()),
                        std::string());
        REQUIRE(
            (m.past == std::vector<std::string>{ Machine::kEarly } && m.lines.size() == 1 && m.reached.size() == 1));
    }

    void whatIsNoTextIsStillRead()
    {
        const auto e = SystemdMachine::entry(
            R"({"PRIORITY":"6","MESSAGE":[104,105,255,10,27],"_COMM":"x","__REALTIME_TIMESTAMP":"1000"})");
        REQUIRE((e && e->line.source == "x"));
        const std::string text = Limits::tidy(e->line).text;
        REQUIRE((text.starts_with("hi") && Text::sanitizeUtf8(text) == text && text.find('\x1b') == std::string::npos));
        REQUIRE(!SystemdMachine::entry(R"({"PRIORITY":"6","MESSAGE":null})"));
        REQUIRE(!SystemdMachine::entry("-- No entries --"));
    }

    void launchdsServicesAreListed()
    {
        Fake f;
        f.on(
            "launchctl print system",
            {
                said(
                  "system = {\n\ttype = system\n\tservices = {\n\t\t       0      - \tcom.example.idle\n\t\t     868      - \torg.example.up\n\t\t   40257   (pe) \tcom.apple.thing\n\t\t      77      - \tcom.updraft.agent\n\t}\n\tother = {\n\t\t 5 - \tnot.one\n\t}\n}\n")
            });
        f.on(
            "launchctl print-disabled system",
            {
                said(
                  "\tdisabled services = {\n\t\t\"com.example.idle\" => disabled\n\t\t\"org.example.off\" => disabled\n\t\t\"org.example.up\" => enabled\n\t}\n")
            });
        const auto all = LaunchdMachine(f.tools()).services();
        const auto at = [&](const char* name)
        {
            return *std::find_if(all.items.begin(), all.items.end(),
                                 [&](const Service& s)
                                 {
                                     return s.name == name;
                                 });
        };

        REQUIRE((all.reason.empty() && all.items.size() == 5));
        REQUIRE((at("org.example.up").state == ServiceState::Running && at("org.example.up").pid == 868 &&
                 at("org.example.up").atStart == AtStart::On && at("org.example.up").fixed.empty()));
        REQUIRE((at("com.example.idle").state == ServiceState::Stopped &&
                 at("com.example.idle").atStart == AtStart::Off && at("org.example.off").atStart == AtStart::Off));
        REQUIRE((at("com.apple.thing").fixed == "system-service" && at("com.updraft.agent").fixed == "own-service"));
        UPDRAFT_COMPARE(LaunchdMachine(f.tools()).act(ServiceOp::Stop, "com.apple.thing"),
                        std::string("system-service"));
        UPDRAFT_COMPARE(LaunchdMachine(f.tools()).act(ServiceOp::Stop, "not.there"), std::string("no-service"));
        REQUIRE(!f.wasAsked("launchctl kill"));
    }

    // launchd as it is: a service with KeepAlive comes back after a signal, one that is disabled can't be loaded, one that isn't loaded can't be started.
    struct Launchd
    {
        test::TempDir dir;
        bool loaded = true, disabled = false, up = true;
        int pid = 500;
        std::vector<std::string> told;

        SystemTools tools()
        {
            SystemTools t;
            t.run = [this](const std::string& p, const std::vector<std::string>& a)
            {
                return p == "/usr/bin/plutil" ? label(a.back()) : launchctl(a);
            };

            t.pause = [](std::chrono::milliseconds) {};
            t.processes = []
            {
                return std::vector<manage::Process>();
            };

            return t;
        }

        static Outcome label(const std::string& file)
        {
            return said(file.ends_with("/a.plist") ? "org.example.other\n" : "org.example.up\n");
        }

        Outcome launchctl(const std::vector<std::string>& a)
        {
            const std::string& what = a[0];

            if (what == "print" && a[1] == "system")
            {
                return said(
                    "\tservices = {\n" +
                    (loaded ? "\t\t " + std::to_string(up ? pid : 0) + " - \torg.example.up\n" : std::string()) +
                    "\t}\n");
            }

            if (what == "print-disabled")
            {
                return said(std::string("\t\t\"org.example.up\" => ") + (disabled ? "disabled\n" : "enabled\n"));
            }

            if (what == "print")
            {
                return said("", loaded ? 0 : 113);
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
                    return said("Bootstrap failed: 5: Input/output error", 5);
                }

                loaded = up = true;
                ++pid;
            }
            else if (!loaded)
            {
                return said("Could not find service", 113);
            }
            else if (what == "bootout")
            {
                loaded = up = false;
                return said("", 36);
            }
            else if (what == "kill" || a[1] == "-k")
            {
                ++pid;
            }

            return said("");
        }
    };

    void aServiceLaunchdKeepsAliveStaysOff()
    {
        Launchd d;

        for (const char* f : { "a.plist", "z.plist", "notes.txt" })
        {
            REQUIRE(base::Fs::writeFileAtomic(d.dir.filePath(f), "x"));
        }

        LaunchdMachine m(d.tools());
        m.daemons = d.dir.path();
        const auto act = [&](ServiceOp op)
        {
            return m.act(op, "org.example.up");
        };

        UPDRAFT_COMPARE(act(ServiceOp::Stop), std::string("comes-back")); // it is still to start: said, not hidden
        REQUIRE((act(ServiceOp::Disable).empty() && act(ServiceOp::Stop).empty() && !d.up));
        UPDRAFT_COMPARE(act(ServiceOp::Start), std::string("failed")); // launchd starts nothing that is disabled
        d.told.clear();
        REQUIRE((act(ServiceOp::Enable).empty() && d.up));
        REQUIRE(d.told == std::vector<std::string>
        {
            "enable system/org.example.up", "bootstrap system " + d.dir.path() + "/z.plist"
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

        Fake f;
        const auto tail = said("{\"count\":1,\"finished\":1}\n");
        f.on("log show",
        {
            said(line("15:19:59", "Default", "newest")),
            said(line("15:10:00", "Error", "older") + line("15:11:00", "Default", "old")), tail
        });
        f.on("log stream", { said("Filtering the log data\n" + line("15:20:10", "Fault", "live")) });
        Heard h;
        LaunchdMachine(f.tools()).log({ 60, LogLevel::Info, "com.example", {}, 200, true }, h.sink());
        REQUIRE_MESSAGE(h.lines.size() == 4, h.lines.size());
        REQUIRE((h.lines[0].text == "older" && h.lines[1].text == "old" && h.lines[2].text == "newest" &&
                 h.lines[3].text == "live" && h.before == 3));
        REQUIRE((h.lines[0].source == "logd" && h.lines[0].level == LogLevel::Error &&
                 h.lines[2].level == LogLevel::Info && h.lines[2].ms == 1798229999956));
        REQUIRE(h.past == std::vector<std::string>{ "" });
        REQUIRE((h.reached.size() > 3 && std::is_sorted(h.reached.rbegin(), h.reached.rend()) &&
                 h.reached.front() - h.reached.back() == 59 * 60 * 1000));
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
        std::sort(all.begin(), all.end(),
                  [](const auto& a, const auto& b)
                  {
                      return a.pid < b.pid;
                  });
        UPDRAFT_COMPARE(all.size(), std::size_t(3));
        const auto& p = all[0];
        REQUIRE((p.pid == 42 && p.parent == 1 && p.name == "a) b (c)" && p.command == "prog --x y z" &&
                 p.user == "4242424" && p.started == 5555 && p.cpuMs == 370 && p.memory == 40960 && p.fixed.empty()));
        REQUIRE((all[1].fixed == "system-process" && all[2].fixed == "own-process"));
    }

    // One of the test's own, and no other: with another start it is not touched.
    void aProcessOfOnesOwnIsEnded()
    {
#ifndef _WIN32
        std::atomic<std::int64_t> pid{ 0 };
        Outcome ended;
        std::thread runs(
            [&]
            {
                base::Process::Options o;
                o.timeoutMs = 60000;
                o.onStarted = [&](std::int64_t id)
                {
                    pid = id;
                };

                ended = base::Process::run("/bin/sleep", { "50" }, o);
            });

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
        const auto p = [](std::uint64_t pid, const char* user, const char* name)
        {
            manage::Process one;
            one.pid = pid;
            one.user = user;
            one.name = name;
            return one;
        };

        const auto own =
            manage::ProcessTable::ownOf(
            {
                p(1, "root", "launchd"), p(7, "kim", "updraft"), p(8, "kim", "Editor"), p(9, "lee", "Editor"),
                p(10, "kim", "loginwindow"), p(11, "", "ghost")
            },
                                        7);
        UPDRAFT_COMPARE(own.size(), std::size_t(3));
        REQUIRE((own[0].fixed == "own-process" && own[1].fixed.empty() && own[2].fixed == "session-process"));
        REQUIRE(manage::ProcessTable::ownOf({ p(1, "root", "launchd") }, 7).empty()); // not known whose it is: nothing

        if (!manage::ProcessTable::forPerson())
        {
            return;
        }

        const auto all = manage::ProcessTable::own();
        REQUIRE((!all.empty() && std::all_of(all.begin(), all.end(),
                                             [&](const auto& one)
                                             {
                                                 return one.user == all[0].user;
                                             })));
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
