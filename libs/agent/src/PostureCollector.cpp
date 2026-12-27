#include "updraft/agent/PostureCollector.h"

#include "updraft/agent/BlockDevices.h"
#include "updraft/agent/OsUpdates.h"
#include "updraft/agent/Reboot.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <system_error>

#ifdef __HAIKU__
#include <OS.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#include <sys/time.h>
#endif

namespace updraft::agent
{

namespace fs = std::filesystem;
using base::Fs;
using base::Text;
using base::TimePoint;
using Outcome = base::Process::Outcome;

namespace
{

constexpr int kToolTimeoutMs = 20000;
constexpr std::size_t kToolOutput = 1024 * 1024;
constexpr auto kFreshLists = std::chrono::hours(24 * 7); // older package lists would say "nothing to update" wrongly

TimePoint fromUnix(std::int64_t seconds)
{
    return TimePoint(std::chrono::seconds(seconds));
}

bool refused(const Outcome& o)
{
    const std::string said = Text::lower(o.output);
    return Text::contains(said, "permission denied") || Text::contains(said, "not permitted") ||
           Text::contains(said, "must be root");
}

// Linux, below a root folder.
class LinuxPosture
{
public:
    LinuxPosture(const std::string& root, const PostureCollector::Exec& exec)
        : m_root(root),
          m_exec(exec)
    {}

    PostureFact diskEncryption() const
    {
        const auto mountinfo = Fs::readFile(m_root + "/proc/self/mountinfo", kToolOutput);
        const auto mount = mountinfo ? PostureParser::rootMount(*mountinfo) : std::nullopt;

        if (!mount)
        {
            return PostureFact::unknown("output");
        }

        const BlockDevices devices(m_root);
        std::string name = devices.byNumber(mount->device);

        if (name.empty())
        {
            name = devices.byPath(mount->source); // btrfs has a device number of its own
        }

        if (name.empty())
        {
            return PostureFact::unknown("unsupported"); // overlay, ZFS, NFS
        }

        const auto luks = mount->type == "btrfs" ? devices.all(devices.btrfsMembers(name)) : devices.luks(name);
        return luks == BlockDevices::Luks::Unknown ? PostureFact::unknown("unsupported")
                                                   : PostureFact::onOff(luks == BlockDevices::Luks::Yes);
    }

    PostureFact secureBoot() const
    {
        const std::string variable =
            m_root + "/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c";

        if (!Fs::existsAny(variable))
        {
            return PostureFact::unknown("unsupported"); // no UEFI, or a container that hides it
        }

        const auto bytes = Fs::readFile(variable, 64);
        return bytes ? PostureParser::secureBootVariable(*bytes) : PostureFact::unknown("permission");
    }

    // ufw or firewalld running is a firewall. Neither running is not "off": the rules may be nftables' own.
    PostureFact firewall() const
    {
        if (active("firewalld.service"))
        {
            return PostureFact::onOff(true);
        }

        const auto ufw = Fs::readFile(m_root + "/etc/ufw/ufw.conf", 64 * 1024);
        if (ufw && PostureParser::ufwEnabled(*ufw) == true && active("ufw.service"))
        {
            return PostureFact::onOff(true);
        }

        const PostureFact nft =
            tool({ "/usr/sbin/nft", "/sbin/nft" }, { "list", "ruleset" },
                 [](const Outcome& o)
                 {
                     return o.exitCode == 0 ? PostureParser::nftRuleset(o.output) : PostureFact::unknown("failed");
                 });
        // nft does not show rules of the older iptables, so "off" needs their table to be absent
        const bool off = nft.known() && nft.value.asString() == "off";
        return off && legacyFilter() ? PostureFact::unknown("rules") : nft;
    }

    PostureFact rebootPending() const
    {
        if (exists("/run/reboot-required") || exists("/var/run/reboot-required"))
        {
            return PostureFact::yesNo(true);
        }

        if (exists("/usr/bin/needs-restarting"))
        {
            return tool({ "/usr/bin/needs-restarting" }, { "-r" },
                        [](const Outcome& o)
                        {
                            return PostureParser::needsRestarting(o.exitCode, o.output);
                        });
        }

        // the missing file means "no" only where the package that writes it is installed
        return exists("/usr/share/update-notifier/notify-reboot-required") ? PostureFact::yesNo(false)
                                                                           : PostureFact::unknown("unsupported");
    }

    // From the package lists the machine has already fetched; neither tool goes online with these arguments.
    PostureFact updatesPending() const
    {
        if (exists("/usr/bin/apt-get"))
        {
            if (!aptLists() || !fresh({ "/var/lib/apt/lists", "/var/lib/apt/periodic/update-success-stamp" }))
            {
                return PostureFact::unknown("stale");
            }

            return tool({ "/usr/bin/apt-get" }, { "-s", "-o", "Debug::NoLocking=1", "dist-upgrade" },
                        [](const Outcome& o)
                        {
                            return o.exitCode == 0 ? PostureParser::aptSimulation(o.output)
                                                   : PostureFact::unknown("failed");
                        });
        }

        if (!exists("/usr/bin/dnf"))
        {
            return PostureFact::unknown("unsupported");
        }

        if (!freshDnf())
        {
            return PostureFact::unknown("stale");
        }

        return tool({ "/usr/bin/dnf" }, { "-C", "check-update" },
                    [](const Outcome& o)
                    {
                        return PostureParser::dnfCheckUpdate(o.exitCode, o.output);
                    });
    }

    std::optional<TimePoint> bootedAt() const
    {
        const auto stat = Fs::readFile(m_root + "/proc/stat", 4 * kToolOutput);
        const auto s = stat ? PostureParser::bootSeconds(*stat) : std::nullopt;
        return s ? std::optional(fromUnix(*s)) : std::nullopt;
    }

private:
    bool exists(const std::string& path) const { return Fs::existsAny(m_root + path); }

    // The first of these programs that is installed.
    PostureFact tool(const std::vector<std::string>& programs, const std::vector<std::string>& args,
                     const std::function<PostureFact(const Outcome&)>& parse) const
    {
        const auto it = std::find_if(programs.begin(), programs.end(),
                                     [this](const std::string& p)
                                     {
                                         return exists(p);
                                     });
        return it == programs.end() ? PostureFact::unknown("no-tool") : PostureCollector::run(m_exec, *it, args, parse);
    }

    bool active(const std::string& unit) const
    {
        const PostureFact f =
            tool({ "/usr/bin/systemctl", "/bin/systemctl" }, { "is-active", unit },
                 [](const Outcome& o)
                 {
                     return PostureFact::onOff(o.exitCode == 0 && Text::trimmed(o.output) == "active");
                 });
        return f.known() && f.value.asString() == "on";
    }

    // The older iptables' filter table is loaded, or whether it is cannot be read.
    bool legacyFilter() const
    {
        const std::string names = "/proc/net/ip_tables_names";
        const auto text = exists(names) ? Fs::readFile(m_root + names, 4096) : std::optional<std::string>("");
        return !text || Text::contains(*text, "filter");
    }

    bool fresh(const std::vector<std::string>& paths) const
    {
        return std::any_of(paths.begin(), paths.end(),
                           [this](const std::string& p)
                           {
                               std::error_code ec;
                               const auto written = fs::last_write_time(Fs::path(m_root + p), ec);
                               return !ec && fs::file_time_type::clock::now() - written < kFreshLists;
                           });
    }

    // Whether apt has any package list: with none (cleaned away, never fetched) it finds nothing to update. The files keep
    // the server's dates, so when they were fetched shows only on the folder.
    bool aptLists() const
    {
        std::error_code ec;
        for (fs::directory_iterator it(Fs::path(m_root + "/var/lib/apt/lists"), ec), end; !ec && it != end;
             it.increment(ec))
        {
            if (Text::contains(Fs::utf8(it->path().filename()), "_Packages"))
            {
                return true;
            }
        }

        return false;
    }

    bool freshDnf() const
    {
        std::vector<std::string> lists;

        for (const char* cache : { "/var/cache/dnf", "/var/cache/libdnf5" })
        {
            std::error_code ec;
            for (fs::directory_iterator it(Fs::path(m_root + cache), ec), end; !ec && it != end; it.increment(ec))
            {
                lists.push_back(std::string(cache) + "/" + Fs::utf8(it->path().filename()) + "/repodata/repomd.xml");
            }
        }

        return fresh(lists);
    }

    const std::string& m_root;
    const PostureCollector::Exec& m_exec;
};

} // namespace

base::Json Posture::toJson(TimePoint now) const
{
    base::Json out = base::Json::Object{};
    const auto put = [&](const std::string& key, const PostureFact& f)
    {
        out.set(key, f.known() ? f.value : base::Json("unknown"));

        if (!f.known())
        {
            out.set(key + ".reason", f.reason.empty() ? std::string("failed") : f.reason);
        }
    };

    for (const auto& [key, fact] : facts)
    {
        put(key, fact);
    }

    const auto age = bootedAt ? std::chrono::duration_cast<std::chrono::seconds>(now - *bootedAt).count() : -1;
    put("os.last_boot",
        age >= 0 ? PostureFact::of(double(age)) : PostureFact::unknown("failed")); // < 0: the clock was set back
    return out;
}

PostureCollector::Exec PostureCollector::processExec(Cancelled cancelled)
{
    return [cancelled = std::move(cancelled)](const std::string& program, const std::vector<std::string>& args)
    {
        base::Process::Options o;
        o.timeoutMs = kToolTimeoutMs;
        o.maxOutput = kToolOutput;
        o.cancelled = cancelled;
        o.workingDir = "/";
        base::Environment env; // nothing of the agent's own; plain English output
        env.insert("PATH", "/usr/bin:/bin:/usr/sbin:/sbin");
        env.insert("LC_ALL", "C");
        o.environment = env;
        return base::Process::run(program, args, o);
    };
}

// The parser sees only complete output; a program that did not start, finish or stay within its limits has its own reason.
PostureFact PostureCollector::run(const Exec& exec, const std::string& program, const std::vector<std::string>& args,
                                  const Parse& parse)
{
    const Outcome o = exec(program, args);

    if (!o.started)
    {
        return PostureFact::unknown("no-tool");
    }

    if (o.cancelled)
    {
        return PostureFact::unknown("stopped");
    }

    if (o.timedOut)
    {
        return PostureFact::unknown("timeout");
    }

    if (o.outputTooLarge)
    {
        return PostureFact::unknown("output");
    }

    if (o.crashed)
    {
        return PostureFact::unknown("failed");
    }

    const PostureFact f = parse(o);
    return !f.known() && o.exitCode != 0 && refused(o) ? PostureFact::unknown("permission") : f;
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

    const PostureFact count = read("RecommendedUpdates",
                                   [&](const Outcome& o)
                                   {
                                       found = o.output;
                                       return o.exitCode == 0 ? PostureFact::of(0) : PostureFact::unknown("output");
                                   });
    if (!count.known())
    {
        return count;
    }

    return read("LastSuccessfulDate",
                [&](const Outcome& o)
                {
                    return o.exitCode == 0 ? OsUpdates::macWaiting(found, o.output, now)
                                           : PostureFact::unknown("output");
                });
}

// macOS has no way to read Secure Boot or a pending restart with a plain read-only command, so they are sent as unknown.
Posture PostureCollector::mac(const Exec& exec, std::optional<TimePoint> bootedAt, TimePoint now)
{
    using Read = PostureFact (*)(std::string_view);

    struct Tool
    {
        const char *fact, *program, *arg;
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

    Posture p;
    p.bootedAt = bootedAt;

    for (const Tool& t : kTools)
    {
        p.facts[t.fact] = run(exec, t.program, { t.arg },
                              [&t](const Outcome& o)
                              {
                                  return o.exitCode == 0 || o.exitCode == t.otherExit ? t.read(o.output)
                                                                                      : PostureFact::unknown("failed");
                              });
    }

    p.facts["os.updates_pending"] = macUpdates(exec, now);

    for (const char* fact : { "security.secure_boot", "os.reboot_pending" })
    {
        p.facts[fact] = PostureFact::unknown("unsupported");
    }

    return p;
}

Posture PostureCollector::fromRoot(const std::string& root, const Exec& exec)
{
    const LinuxPosture os(root, exec);
    Posture p;

    p.facts =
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

    p.bootedAt = os.bootedAt();
    return p;
}

std::optional<TimePoint> PostureCollector::macBootTime()
{
#ifdef __APPLE__
    timeval boot{};
    std::size_t size = sizeof boot;
    if (sysctlbyname("kern.boottime", &boot, &size, nullptr, 0) == 0 && boot.tv_sec > 0)
    {
        return fromUnix(boot.tv_sec);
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
    Posture p;

    for (const char* fact :
    {
        "security.disk_encryption", "security.firewall", "security.secure_boot", "os.reboot_pending",
        "os.updates_pending"
    })
    {
        p.facts[fact] = PostureFact::unknown("unsupported");
    }

    p.bootedAt = fromUnix(real_time_clock() - BootMark::now().uptimeMs / 1000);
    return p;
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
