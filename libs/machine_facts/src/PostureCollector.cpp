#include "updraft/machine_facts/PostureCollector.h"

#include "LinuxPosture.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/BlockDevices.h"
#include "updraft/machine_facts/BootMark.h"
#include "updraft/machine_facts/OsUpdates.h"
#include "updraft/machine_facts/Posture.h"
#include "updraft/machine_facts/PostureRunner.h" // or the DLL would not have it

#ifdef __HAIKU__
#include <OS.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#include <sys/time.h>
#endif

namespace updraft::agent
{

using base::Text;
using base::TimePoint;
using Outcome = base::Process::Outcome;

namespace
{

constexpr int kToolTimeoutMs = 20000;

}

bool PostureCollector::refused(const Outcome& o)
{
    const std::string said = Text::lower(o.output);

    return Text::contains(said, "permission denied") || Text::contains(said, "not permitted") ||
           Text::contains(said, "must be root");
}

PostureCollector::Exec PostureCollector::processExec(Cancelled cancelled)
{
    return [cancelled = std::move(cancelled)](const std::string& program, const std::vector<std::string>& args)
    {
        base::Process::Options options;
        options.timeoutMs = kToolTimeoutMs;
        options.maxOutput = LinuxPosture::kToolOutput;
        options.cancelled = cancelled;
        options.workingDir = "/";
        base::Environment env; // nothing of the agent's own; plain English output

        env.insert("PATH", "/usr/bin:/bin:/usr/sbin:/sbin");
        env.insert("LC_ALL", "C");
        options.environment = env;
        return base::Process::run(program, args, options);
    };
}

// The parser sees only complete output; a program that did not start, finish or stay within its limits has its own
// reason.
PostureFact PostureCollector::run(const Exec& exec, const std::string& program, const std::vector<std::string>& args,
                                  const Parse& parse)
{
    const Outcome outcome = exec(program, args);

    if (!outcome.started)
    {
        return PostureFact::unknown("no-tool");
    }

    if (outcome.cancelled)
    {
        return PostureFact::unknown("stopped");
    }

    if (outcome.timedOut)
    {
        return PostureFact::unknown("timeout");
    }

    if (outcome.outputTooLarge)
    {
        return PostureFact::unknown("output");
    }

    if (outcome.crashed)
    {
        return PostureFact::unknown("failed");
    }

    const PostureFact fact = parse(outcome);

    return !fact.known() && outcome.exitCode != 0 && refused(outcome) ? PostureFact::unknown("permission") : fact;
}

// What macOS found at its own last check, from its settings file: nothing goes online.
PostureFact PostureCollector::macUpdates(const Exec& exec, TimePoint now)
{
    std::string found;

    const auto read = [&](const std::string& key, const Parse& parse)
    {
        return run(exec, "/usr/bin/plutil",
                   { "-extract", key, "raw", "-o", "-", "/Library/Preferences/com.apple.SoftwareUpdate.plist" }, parse);
    };

    const auto out = [&](const Outcome& o)
    {
        found = o.output;
        return o.exitCode == 0 ? PostureFact::of(0) : PostureFact::unknown("output");
    };

    const PostureFact count = read("RecommendedUpdates", out);
    if (!count.known())
    {
        return count;
    }

    const auto readDate = [&](const Outcome& o)
    {
        return o.exitCode == 0 ? OsUpdates::macWaiting(found, o.output, now) : PostureFact::unknown("output");
    };

    return read("LastSuccessfulDate", readDate);
}

std::map<std::string, PostureFact> PostureCollector::macTools(const Exec& exec)
{
    using Read = PostureFact (*)(std::string_view);

    struct Tool
    {
        const char* fact;
        const char* program;
        const char* arg;
        Read read;
        int otherExit;
    };

    static const Tool kTools[] =
    {
        {
            "security.disk_encryption",
            "/usr/bin/fdesetup",
            "status",
            &PostureParser::fileVault,
            0
        },
        {
            "security.firewall",
            "/usr/libexec/ApplicationFirewall/socketfilterfw",
            "--getglobalstate",
            &PostureParser::macFirewall,
            0
        },
        {
            "security.sip",
            "/usr/bin/csrutil",
            "status",
            &PostureParser::sip,
            0
        },
        {
            "security.gatekeeper",
            "/usr/sbin/spctl",
            "--status",
            &PostureParser::gatekeeper,
            1
        }, // some versions exit 1 for "disabled"
    };

    std::map<std::string, PostureFact> facts;

    for (const Tool& t : kTools)
    {
        const auto parse = [&t](const Outcome& o)
        {
            return o.exitCode == 0 || o.exitCode == t.otherExit ? t.read(o.output) : PostureFact::unknown("failed");
        };

        facts[t.fact] = run(exec, t.program, { t.arg }, parse);
    }

    return facts;
}

// macOS has no way to read Secure Boot or a pending restart with a plain read-only command, so they are sent as
// unknown.
Posture PostureCollector::mac(const Exec& exec, std::optional<TimePoint> bootedAt, TimePoint now)
{
    Posture posture;
    posture.bootedAt = bootedAt;
    posture.facts = macTools(exec);
    posture.facts["os.updates_pending"] = macUpdates(exec, now);

    for (const char* fact : { "security.secure_boot", "os.reboot_pending" })
    {
        posture.facts[fact] = PostureFact::unknown("unsupported");
    }

    return posture;
}

Posture PostureCollector::fromRoot(const std::string& root, const Exec& exec)
{
    const LinuxPosture os(root, exec);
    Posture posture;

    posture.facts =
    {
        {
            "security.disk_encryption",
            os.diskEncryption()
        },
        {
            "security.firewall",
            os.firewall()
        },
        {
            "security.secure_boot",
            os.secureBoot()
        },
        {
            "os.reboot_pending",
            os.rebootPending()
        },
        {
            "os.updates_pending",
            os.updatesPending()
        }
    };

    posture.bootedAt = os.bootedAt();
    return posture;
}

std::optional<TimePoint> PostureCollector::macBootTime()
{
#ifdef __APPLE__
    timeval boot{};
    std::size_t size = sizeof boot;
    if (sysctlbyname("kern.boottime", &boot, &size, nullptr, 0) == 0 && boot.tv_sec > 0)
    {
        return LinuxPosture::fromUnix(boot.tv_sec);
    }
#endif

    return std::nullopt;
}

Posture PostureCollector::collect(const Cancelled& cancelled)
{
#if defined(__APPLE__)
    return mac(processExec(cancelled), macBootTime());
#elif defined(__linux__)
    return fromRoot("", processExec(cancelled));
#elif defined(_WIN32)
    return windows(cancelled);
#elif defined(__HAIKU__)
    // It has no disk encryption, firewall or Secure Boot to ask about; that is said as such, never as "off".
    (void)cancelled;

    Posture posture;

    for (const char* fact :
    {
        "security.disk_encryption", "security.firewall", "security.secure_boot", "os.reboot_pending",
        "os.updates_pending"
    })
    {
        posture.facts[fact] = PostureFact::unknown("unsupported");
    }

    posture.bootedAt = LinuxPosture::fromUnix(real_time_clock() - BootMark::now().uptimeMs / 1000);
    return posture;
#else
    (void)cancelled;
    return {};
#endif
}

#ifndef _WIN32
Posture PostureCollector::windows(const Cancelled&)
{
    return {};
} // PostureWindows.cpp has the real one

#endif

} // namespace updraft::agent
