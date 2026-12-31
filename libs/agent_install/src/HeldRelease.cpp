#include "updraft/agent_install/HeldRelease.h"

#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/model/InstallerSpec.h"

#include <chrono>

namespace updraft::agent
{

PendingRelease HeldRelease::record(const InstallJob& job, const PendingRelease& old, const HoldRule::Merge& merge) const
{
    PendingRelease release;

    if (merge.keepSince && old.has("since"))
    {
        release.set("since", old.member("since"));
    }
    else
    {
        release.setTime("since", now);
    }

    release.set("version", job.spec.version)
        .set("from", job.from)
        .set("mode", mode)
        .set("reason", reason)
        .set("notes", base::Text::leftUtf16(job.manifest.notesMarkdown, 64 * 1024));

    if (job.manifest.released)
    {
        release.set("released", base::Time::toIso(*job.manifest.released, false));
    }

    if (reason == "attended")
    {
        release.set("external", base::Json()
                                    .set("installer", job.artifact.installer->toJson())
                                    .set("sha256", job.artifact.sha256)
                                    .set("size", double(job.artifact.size))
                                    .set("url", job.artifact.url));
    }

    if (until)
    {
        release.setTime("installAt", *until);
    }

    for (const char* key : { "approved", "when" })
    {
        if (merge.keepApproval && old.has(key))
        {
            release.set(key, old.member(key));
        }
    }

    if (reason == "in-use")
    {
        release.set("app", job.openApp);

        if (!job.spec.automatic)
        {
            release.set("approved", true).set("when", "now");
        }
    }

    if (job.spec.forceAfterHours >= 0 && !HoldRule::fetchedAhead(reason))
    {
        base::TimePoint base = release.time("since").value_or(now);

        if (floor && *floor > base)
        {
            base = *floor;
        }

        release.setTime("forceAt", base + std::chrono::hours(job.spec.forceAfterHours));
    }

    return release;
}

std::string HeldRelease::message(const std::string& version) const
{
    if (reason == "attended")
    {
        return version + " is downloaded and verified; its installer needs you: start it from the agent window";
    }

    if (reason == "approval")
    {
        return version + " is downloaded and verified; waiting for approval to install it";
    }

    if (reason == "in-use")
    {
        return version + " is downloaded and verified; it installs once the application is closed";
    }

    if (HoldRule::fetchedAhead(reason))
    {
        return version + " is downloaded and verified ahead of time (" +
               (reason == "next" ? "announced" : "rollout not reached yet") +
               "); it installs when it becomes this machine's target";
    }

    const std::string when = until ? " until " + base::LocalTime::text(*until) : std::string();

    return version + " is downloaded and verified; installing waits for " +
           (reason == "window" ? "the maintenance window" : "its scheduled time") + when;
}

} // namespace updraft::agent
