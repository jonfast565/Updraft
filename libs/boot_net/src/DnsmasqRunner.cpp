#include "updraft/boot_net/DnsmasqRunner.h"

#include "updraft/boot_net/Problem.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/boot_net/DnsmasqConfig.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <thread>

#ifndef _WIN32
#include <csignal>
#endif

namespace updraft::boot_net
{

using base::Fs;
namespace fs = std::filesystem;

// dnsmasq in the foreground on a thread of its own, its log read line by line. When it stops by itself it is started
// again after a pause; after five stops within five minutes it is given up and the owner is told.
class DnsmasqRunner::Supervisor
{
public:
    using Clock = std::chrono::steady_clock;

    Supervisor(std::string program, std::string conf, std::chrono::milliseconds pause,
               std::function<void(std::string)> onLine, std::function<void(std::string)> onGiveUp)
        : m_program(std::move(program)),
          m_conf(std::move(conf)),
          m_pause(pause),
          m_onLine(std::move(onLine)),
          m_onGiveUp(std::move(onGiveUp))
    {}

    ~Supervisor()
    {
        m_stop = true;

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    void start()
    {
        const auto work = [this]
        {
            loop();
        };

        m_thread = std::thread(work);
    }

    // Whether it stopped within `time` of its first start, and what it said last: a port that is taken shows there and
    // not in --test.
    std::string stoppedWithin(std::chrono::milliseconds time)
    {
        std::unique_lock lock(m_mutex);

        const auto hasStopped = [this]
        {
            return !m_firstStop.empty();
        };

        m_stopped.wait_for(lock, time, hasStopped);
        return m_firstStop;
    }

    void reload() // dnsmasq reads its hosts file again on SIGHUP
    {
#ifndef _WIN32
        if (const std::int64_t pid = m_pid.load(); pid > 0)
        {
            ::kill(pid_t(pid), SIGHUP);
        }
#endif
    }

private:
    void loop()
    {
        std::vector<Clock::time_point> stops;
        while (!m_stop)
        {
            const auto outcome = runOnce();

            if (m_stop)
            {
                return;
            }

            stops.push_back(Clock::now());
            noteStop(outcome);

            const auto matches = [](Clock::time_point t)
            {
                return Clock::now() - t > std::chrono::minutes(5);
            };

            std::erase_if(stops, matches);

            if (stops.size() >= 5)
            {
                return m_onGiveUp("dnsmasq stopped five times in five minutes: " + outcome);
            }

            for (int i = 0; i < 20 * int(stops.size()) && !m_stop; ++i)
            {
                std::this_thread::sleep_for(m_pause / 20);
            }
        }
    }

    void noteStop(const std::string& outcome)
    {
        const std::lock_guard lock(m_mutex);

        if (m_firstStop.empty())
        {
            m_firstStop = m_lastLine.empty() ? outcome : outcome + ": " + m_lastLine;
        }

        m_stopped.notify_all();
    }

    std::string runOnce()
    {
        std::string pending;
        base::Process::Options options;
        options.timeoutMs = INT_MAX;

        options.cancelled = [this]
        {
            return m_stop.load();
        };

        options.onStarted = [this](std::int64_t pid)
        {
            m_pid = pid;
        };

        options.onOutput = [&](std::string_view data)
        {
            pending.append(data);

            for (std::size_t nl = pending.find('\n'); nl != std::string::npos; nl = pending.find('\n'))
            {
                m_lastLine = pending.substr(0, nl);
                m_onLine(m_lastLine);
                pending.erase(0, nl + 1);
            }
        };

        const auto result = base::Process::run(m_program, { "--keep-in-foreground", "--conf-file=" + m_conf }, options);

        m_pid = 0;
        return result.started ? "exit code " + std::to_string(result.exitCode) : result.error;
    }

    std::string m_program;
    std::string m_conf;
    std::chrono::milliseconds m_pause;
    std::function<void(std::string)> m_onLine;
    std::function<void(std::string)> m_onGiveUp;
    std::string m_lastLine; // of its log; the thread's own
    std::mutex m_mutex;
    std::condition_variable m_stopped;
    std::string m_firstStop;
    std::atomic<bool> m_stop{ false };
    std::atomic<std::int64_t> m_pid{ 0 };
    std::thread m_thread;
};

DnsmasqRunner::DnsmasqRunner(Options options, Events events)
    : m_o(std::move(options)),
      m_events(std::move(events))
{}

DnsmasqRunner::~DnsmasqRunner() = default;

bool DnsmasqRunner::publish(const std::string& path, std::string_view text)
{
    if (!Fs::writeFileAtomic(path, text, Fs::Access::KeepOrShared))
    {
        return false;
    }

    std::error_code ec;

    fs::permissions(Fs::path(path), fs::perms(0644), fs::perm_options::replace, ec);
    return !ec;
}

Problem DnsmasqRunner::prepare(const std::vector<BootHost>& hosts)
{
    std::string err;
    const std::string tftp = m_o.workDir + "/tftp";

    if (!Fs::makeDirs(tftp, &err))
    {
        return { "io", "cannot create " + tftp + ": " + err };
    }

    std::error_code ec;
    for (const std::string& d : { m_o.workDir, tftp })
    {
        fs::permissions(Fs::path(d), fs::perms(0755), fs::perm_options::replace, ec);
    }

    if (const Problem problem = copyLoaders(tftp))
    {
        return problem;
    }

    const DnsmasqConfig::Paths paths
    {
        m_o.workDir + "/hosts",
        tftp,
        m_o.workDir + "/dnsmasq.leases",
        m_o.workDir + "/dnsmasq.pid"
    };

    if (!publish(paths.hostsFile, DnsmasqConfig::hosts(hosts)) ||
        !publish(configPath(), DnsmasqConfig::text(m_o.network, paths)))
    {
        return { "io", "cannot write dnsmasq's files in " + m_o.workDir };
    }

    return {};
}

// The pinned iPXE programs, under the names dnsmasq's config hands out.
Problem DnsmasqRunner::copyLoaders(const std::string& tftp) const
{
    const BootNetwork& network = m_o.network;
    for (const auto& [pin, as] :
         {
             std::pair{ network.ipxeBios, "undionly.kpxe" },
             std::pair{ network.ipxeEfi, "ipxe.efi" },
             std::pair{ network.ipxeArm64, "ipxe-arm64.efi" }
         })
    {
        if (pin.empty())
        {
            continue;
        }

        const auto bytes = Fs::readFile(m_o.filesDir + "/" + pin.name, 16 * 1024 * 1024);

        if (!bytes || base::Crypto::sha256Hex(*bytes) != pin.sha256)
        {
            return { "file", pin.name + " is not in " + m_o.filesDir + " or does not match its hash" };
        }

        if (!publish(tftp + "/" + as, *bytes))
        {
            return { "io", "cannot copy " + pin.name + " for TFTP" };
        }
    }

    return {};
}

Problem DnsmasqRunner::run()
{
    const std::string program = m_o.programs.find(m_o.program);

    if (program.empty())
    {
        return
        {
            "dnsmasq",
            "dnsmasq is not installed, not where netboot.dnsmasq says, or root may not run it because other people can change it (sudo updraftd protect-dnsmasq)"
        };
    }

    base::Process::Options test;
    test.timeoutMs = 30000;

    const auto checked = base::Process::run(program, { "--test", "--conf-file=" + configPath() }, test);
    if (!checked.ok())
    {
        return { "dnsmasq", "dnsmasq refused its config: " + checked.output + checked.error };
    }

    const auto onLogLine = [this](const std::string& line)
    {
        if (const auto lease = DnsmasqConfig::leaseFromLog(line); lease && m_events.lease)
        {
            m_events.lease(*lease);
        }
    };

    const auto onGaveUp = [this](const std::string& why)
    {
        if (m_events.gaveUp)
        {
            m_events.gaveUp({ "dnsmasq", why });
        }
    };

    m_supervisor = std::make_unique<Supervisor>(program, configPath(), m_o.pause, onLogLine, onGaveUp);
    m_supervisor->start();

    if (const std::string why = m_supervisor->stoppedWithin(m_o.settle); !why.empty())
    {
        m_supervisor.reset();
        return { "dnsmasq", "dnsmasq stopped at once: " + why };
    }

    return {};
}

void DnsmasqRunner::setHosts(const std::vector<BootHost>& hosts)
{
    publish(m_o.workDir + "/hosts", DnsmasqConfig::hosts(hosts));

    if (m_supervisor)
    {
        m_supervisor->reload();
    }
}

} // namespace updraft::boot_net
