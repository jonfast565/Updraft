#include "HousekeepingOptions.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <cstdlib>

using updraft::base::CommandLine;
using updraft::base::Text;

namespace
{

struct Days
{
    const char *name, *what;
    int recommended;
    std::optional<int> RetentionPolicy::* field;
    int least = 1; // the shortest age accepted, other than 0
};

constexpr Days kDays[] =
{
    {
        "keep-output-days",
        "script output and install log text",
        30,
        &RetentionPolicy::outputDays
    },
    {
        "keep-reports-days",
        "install reports and the list of install logs",
        180,
        &RetentionPolicy::reportsDays,
        RetentionPolicy::kRolloutDays
    },
    {
        "keep-commands-days",
        "finished commands and their results",
        90,
        &RetentionPolicy::commandsDays,
        RetentionPolicy::kRolloutDays
    },
    {
        "keep-audit-days",
        "the server's record of admin actions",
        365,
        &RetentionPolicy::auditDays
    },
};

struct OwnLimit
{
    const char *name, *what;
    int RetentionPolicy::* field;
}; // limited unless the owner says otherwise

constexpr OwnLimit kOwn[] =
{
    {
        "keep-changes-days",
        "Remove what changed on machines after this many days (0 = keep forever; the default is 400).",
        &RetentionPolicy::changesDays
    },
    {
        "keep-help-days",
        "Remove requests for help this many days after the last thing that happened to them (0 = keep forever; the default is 90).",
        &RetentionPolicy::helpDays
    }
};
constexpr const char* kCap = "max-output-mib";
constexpr int kRecommendedCap = 2048;
constexpr std::int64_t kMaxDays = 36500, kMaxMib = 16 * 1024 * 1024; // a century, 16 TiB

bool whole(const std::string& name, const std::string& value, std::int64_t max, std::int64_t* out, std::string* err)
{
    const bool digits = !value.empty() && value.find_first_not_of("0123456789") == std::string::npos;
    if (digits && Text::toInt64(value, out) && *out <= max)
    {
        return true;
    }

    *err = "--" + name + " must be a whole number from 0 (keep forever) to " + std::to_string(max);
    return false;
}

} // namespace

void HousekeepingOptions::add(CommandLine& c)
{
    for (const Days& d : kDays)
    {
        c.add(
        {
            d.name, "days",
            std::string("Remove ") + d.what + " after this many days (0 = keep forever, the default; try " +
                std::to_string(d.recommended) +
                (d.least > 1 ? "; at least " + std::to_string(d.least) + ", and longer than any staged rollout"
                             : "") +
                ").",
            ""
        });
    }

    for (const OwnLimit& d : kOwn)
    {
        c.add({ d.name, "days", d.what, "" });
    }

    c.add(
         {
             kCap, "MiB",
             "Keep at most this much script output and install log text, oldest removed first (0 = no limit, the default; try " +
                 std::to_string(kRecommendedCap) + ").",
             ""
         })
        .add(
        {
            "webhook", "url", "Post each entry of the server's record to this https URL, signed (needs a secret).", ""
        })
        .add(
        {
            "webhook-secret-file", "file",
            "The secret webhook posts are signed with (or UPDRAFT_WEBHOOK_SECRET); never on the command line.", ""
        })
        .add(
            {
                "metrics-token-file", "file",
                "Answer GET /metrics (Prometheus, totals only) to whoever sends the token in this file; at least 16 characters.",
                ""
            })
        .add({ "syslog", "", "Write each entry of the server's record to syslog (not on Windows).", "" });
}

bool HousekeepingOptions::set(const std::string& name, const std::string& value, FleetServer::Options* o,
                              std::string* err)
{
    std::int64_t n = 0;

    for (const Days& d : kDays)
    {
        if (name != d.name)
        {
            continue;
        }

        if (!whole(name, value, kMaxDays, &n, err))
        {
            return false;
        }

        if (n > 0 && n < d.least)
        {
            *err = "--" + name + " must be 0 (keep forever) or at least " + std::to_string(d.least) +
                   ": a staged rollout is judged from this data, and would send commands again without it";
            return false;
        }

        o->retention.*d.field = int(n);
        return true;
    }

    for (const OwnLimit& d : kOwn)
    {
        if (name != d.name)
        {
            continue;
        }

        if (!whole(name, value, kMaxDays, &n, err))
        {
            return false;
        }

        o->retention.*d.field = int(n);
        return true;
    }

    if (name == kCap)
    {
        if (!whole(name, value, kMaxMib, &n, err))
        {
            return false;
        }

        o->retention.outputCapBytes = n * 1024 * 1024;
        return true;
    }

    if (name == "webhook")
    {
        o->auditExport.webhookUrl = value;
        return true;
    }

    if (name == "webhook-secret-file")
    {
        return readSecret(name, value, &o->auditExport.webhookSecret, err);
    }

    if (name == "metrics-token-file")
    {
        return readSecret(name, value, &o->metricsToken, err) &&
               (!o->metricsToken.empty() || (*err = "--metrics-token-file: it is empty", false));
    }

    *err = "unknown option " + name;
    return false;
}

bool HousekeepingOptions::known(const std::string& name)
{
    for (const Days& d : kDays)
    {
        if (name == d.name)
        {
            return true;
        }
    }

    for (const OwnLimit& d : kOwn)
    {
        if (name == d.name)
        {
            return true;
        }
    }

    return name == kCap || name == "webhook" || name == "webhook-secret-file" || name == "metrics-token-file" ||
           name == "syslog";
}

bool HousekeepingOptions::readSecret(const std::string& option, const std::string& path, std::string* out,
                                     std::string* err)
{
    std::string why;
    const auto text = updraft::base::Fs::readFile(path, 4096, &why);

    if (!text)
    {
        *err = "--" + option + ": cannot read it: " + why;
        return false;
    }

    *out = Text::trimmed(*text);
    return true;
}

bool HousekeepingOptions::read(const CommandLine& c, FleetServer::Options* o, std::string* err)
{
    std::vector<std::string> names = { kCap, "webhook", "webhook-secret-file", "metrics-token-file" };

    for (const Days& d : kDays)
    {
        names.push_back(d.name);
    }

    for (const OwnLimit& d : kOwn)
    {
        names.push_back(d.name);
    }

    for (const std::string& name : names)
    {
        if (c.isSet(name) && !set(name, c.value(name), o, err))
        {
            return false;
        }
    }

    if (c.isSet("syslog"))
    {
        o->auditExport.syslog = true;
    }

    if (const char* secret = std::getenv("UPDRAFT_WEBHOOK_SECRET"); secret && o->auditExport.webhookSecret.empty())
    {
        o->auditExport.webhookSecret = Text::trimmed(secret);
    }

    return true;
}

std::string HousekeepingOptions::note(const RetentionPolicy& p)
{
    std::vector<std::string> kept;

    for (const Days& d : kDays)
    {
        if (!(p.*d.field))
        {
            kept.push_back(std::string("  --") + d.name + " " + std::to_string(d.recommended) + "   " + d.what);
        }
    }

    if (!p.outputCapBytes && !RetentionPolicy::limited(p.outputDays))
    {
        kept.push_back(std::string("  --") + kCap + " " + std::to_string(kRecommendedCap) +
                       "   all stored output together");
    }

    if (kept.empty())
    {
        return {};
    }

    return "note: nothing removes the following, so the database keeps growing" +
           std::string(p.commandsDays
                           ? ""
                           : ". Expired commands, also those no machine answered, count towards the " +
                                 std::to_string(CommandQueue::kMaxStored) +
                                 " the server stores until --keep-commands-days is set; then it refuses new pushes") +
           ". Suggested limits; 0 keeps everything without this note:\n" + Text::join(kept, "\n") + "\n";
}
