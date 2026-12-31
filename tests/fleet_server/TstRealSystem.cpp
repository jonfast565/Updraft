// A real Linux with the real agent, kept by a real fleet server as its settings say. Only where somebody names one,
// since it changes that system: a virtual machine made for it, with updraftd in ~/b/apps/updraftd and a user who may
// use sudo. UPDRAFT_LINUX='ssh -i key -p 2231 debian@127.0.0.1' build/mac-debug/tests/tst_real_system
#include "../legacy/FakeAccess.h"
#include "../legacy/FakeValues.h"
#include "../legacy/Ground.h"
#include "OrdersBench.h"
#include "support/Test.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <chrono>
#include <cstdlib>
#include <future>
#include <thread>

using namespace updraft;
using base::Json;
using base::Text;

class TstRealSystem
{
    struct Machine : test::OrdersBench
    {
        const std::string ssh;
        std::shared_future<base::Process::Outcome> agent;

        explicit Machine(const char* how)
            : ssh(how)
        {}

        ~Machine()
        {
            sh("sudo touch /var/lib/realtrial/stop; sudo pkill -x updraftd; sudo systemctl disable --now trialway; sudo rm -f /etc/systemd/system/trialway.service");
        }

        static base::Process::Outcome run(const std::string& line, int timeoutMs)
        {
            base::Process::Options options;
            options.timeoutMs = timeoutMs;
            options.captureStderr = true;

            return base::Process::run("/bin/sh", { "-c", line }, options);
        }

        std::string newCode()
        {
            const auto code = *EnrollCode::from(base::Crypto::randomBytes(EnrollCode::kHalf), sam);
            const auto answer = post("/admin/enrollment/codes",
                                     Json()
                                         .set("hash", code.hash())
                                         .set("uses", 1)
                                         .set("until", base::Time::toIso(base::Time::now() + std::chrono::hours(24))));

            REQUIRE_MESSAGE(answer.status == 200, answer.text);
            return code.text();
        }

        std::string sh(const std::string& line) const
        {
            return Text::trimmed(run(ssh + " '" + line + "'", 30000).output);
        }

        // The agent reaches the server over a small service of that machine, so a setting can cut it off. Something
        // starts the agent again, as systemd would.
        void join()
        {
            const std::string port = std::to_string(s->server().port());
            const std::string relay =
                "import socket,threading\ndef go(a,b):\n  try:\n    while 1:\n      d=a.recv(65536)\n      if not d: break\n      b.sendall(d)\n  except OSError: pass\n  a.close(); b.close()\n"
                "l=socket.create_server((\"127.0.0.1\",8500))\nwhile 1:\n  a,_=l.accept()\n  try: b=socket.create_connection((\"127.0.0.1\"," +
                port +
                "))\n  except OSError: a.close(); continue\n"
                "  threading.Thread(target=go,args=(a,b),daemon=True).start(); threading.Thread(target=go,args=(b,a),daemon=True).start()\n";
            const std::string url = "http://127.0.0.1:8500";
            Json config =
                Json()
                    .set("root_certificate", base::Crypto::toBase64(fleet.root.front().der()))
                    .set("source", Json().set("kind", "https").set("url", url + "/updates"))
                    .set("state_dir", "/var/lib/realtrial/state")
                    .set("report", Json().set("url", url + "/v1/report").set("telemetry", true).set("commands", true))
                    .set("enroll_code", newCode());

            const auto put = [](const std::string& text, const std::string& file)
            {
                return "echo " + base::Crypto::toBase64(text) + " | base64 -d | sudo tee " + file + " >/dev/null; ";
            };

            sh("sudo pkill -x updraftd; sudo rm -rf /var/lib/realtrial; sudo mkdir -p /var/lib/realtrial/state; echo old | sudo tee /etc/realtrial.txt; " +
               put(relay, "/var/lib/realtrial/way.py") + put(config.dump(), "/var/lib/realtrial/agent.json") +
               put("[Service]\nExecStart=/usr/bin/python3 /var/lib/realtrial/way.py\n[Install]\nWantedBy=multi-user.target\n",
                   "/etc/systemd/system/trialway.service") +
               "sudo systemctl daemon-reload; sudo systemctl enable trialway; sudo systemctl restart trialway; sleep 1");

            const std::string loop =
                "while [ ! -e /var/lib/realtrial/stop ]; do $HOME/b/apps/updraftd/updraftd --foreground --config /var/lib/realtrial/agent.json; sleep 1; done";

            auto work = [ssh = ssh, port, loop]
            {
                return run(ssh + " -R " + port + ":127.0.0.1:" + port + " 'sudo sh -c \"" + loop + "\" 2>&1'", 600000);
            };

            agent = std::async(std::launch::async, std::move(work)).share();
        }

        std::string how(const std::string& id)
        {
            return s->call("GET", "/admin/machines/" + machine, admin).body["system"][id].dump();
        }

        std::string changes() { return s->call("GET", "/admin/changes?machine=" + machine, admin).body.dump(); }

        void again() const { sh("sudo pkill -x updraftd"); }

        static bool comes(const std::function<bool()>& f, int seconds)
        {
            for (const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
                 std::chrono::steady_clock::now() < end; std::this_thread::sleep_for(std::chrono::milliseconds(300)))
            {
                if (f())
                {
                    return true;
                }
            }

            return false;
        }

        bool waits() { return s->call("GET", "/admin/machine-settings/waiting", admin).body["files"].size() > 0; }
    };

    static Json json(const char* text) { return *Json::parse(text); }

public:
    void aRealLinux()
    {
        const char* how = std::getenv("UPDRAFT_LINUX");

        if (!how)
        {
            return;
        }

        Machine machine(how);
        const std::string file = "cat /etc/realtrial.txt";

        machine.set(json(
            R"j({"system.apply":"keep","system.files":{"motd":{"system":"linux","path":"/etc/realtrial.txt","text":"new\n"}}})j"));
        machine.join();

        const auto isWaiting = [&]
        {
            return machine.waits();
        };

        REQUIRE_MESSAGE(
            machine.comes(isWaiting, 40),
            (machine.sh("sudo touch /var/lib/realtrial/stop; sudo pkill -x updraftd") + machine.agent.get().output));
        machine.sign();
        machine.machine = machine.OldBench::machine().machine;

        const auto inPlace = [&]
        {
            return Text::contains(machine.how("file:motd"), "in-place");
        };

        CHECK_MESSAGE(machine.comes(inPlace, 60), machine.how("file:motd"));
        UPDRAFT_COMPARE(machine.sh(file), std::string("new"));

        const auto isTrialOver = [&]
        {
            return !machine.settings(machine.machine)["seen"]["trial"].asBool();
        };

        CHECK(machine.comes(isTrialOver, 30));

        machine.sh("echo by hand | sudo tee /etc/realtrial.txt");
        machine.again();

        const auto isFileNew = [&]
        {
            return machine.sh(file) == "new";
        };

        CHECK(machine.comes(isFileNew, 30));

        const auto isPutBack = [&]
        {
            return Text::contains(machine.changes(), "put-back");
        };

        CHECK_MESSAGE(machine.comes(isPutBack, 30), machine.changes());

        // Settings that take the way to the server away, and change the file, too: both come back without anybody's
        // help.
        machine.set(json(
            R"j({"system.files":{"motd":{"system":"linux","path":"/etc/realtrial.txt","text":"cut off\n"}},"system.services":{"way":{"system":"linux","service":"trialway","state":"off"}}})j"));

        const auto isWaitingAgain = [&]
        {
            return machine.waits();
        };

        REQUIRE_MESSAGE(machine.comes(isWaitingAgain, 20),
                        (machine.s->call("GET", "/admin/machine-settings/waiting", machine.admin).text +
                         machine.settings(machine.machine).dump()));
        machine.sign();
        machine.again();

        const auto isServiceStopped = [&]
        {
            return machine.sh("systemctl is-active trialway") == "inactive";
        };

        CHECK(machine.comes(isServiceStopped, 60));

        const auto isFileCutOff = [&]
        {
            return machine.sh(file) == "cut off";
        };

        CHECK(machine.comes(isFileCutOff, 20));

        // Three starts without the server end the trial. The same settings get a second one, and are then refused for
        // good.
        const auto refused = [&]
        {
            return machine.sh("sudo grep -c \"tries.: 2\" /var/lib/realtrial/state/settings.json") == "1";
        };

        for (int i = 0; i < 12 && !refused(); ++i)
        {
            machine.again();
            std::this_thread::sleep_for(std::chrono::seconds(4));
        }

        CHECK(refused());

        const auto isServiceBack = [&]
        {
            return machine.sh("systemctl is-active trialway") == "active";
        };

        CHECK(machine.comes(isServiceBack, 10));

        const auto isFileNewAgain = [&]
        {
            return machine.sh(file) == "new";
        };

        CHECK(machine.comes(isFileNewAgain, 30));

        const auto isUndone = [&]
        {
            return Text::contains(machine.changes(), "undone");
        };

        CHECK_MESSAGE(machine.comes(isUndone, 60), machine.changes());

        const auto told = [&]
        {
            return machine.settings(machine.machine)["seen"]["refused"]["protected"]["final"].asBool();
        };

        CHECK_MESSAGE(machine.comes(told, 30),
                      machine.settings(machine.machine)["seen"].dump()); // and the server knows
    }
};

UPDRAFT_CASE(TstRealSystem, aRealLinux)
