#pragma once
// The machine's protection settings, for compliance rules (report.posture, off by default: they tell an attacker where to
// aim). It only reads: tools run by absolute path with fixed arguments, a time limit and an output limit, never through a
// shell, never elevated and never asking for a password. What it may not read is unknown (permission).

#include "updraft/agent/Export.h"
#include "updraft/agent/PostureParser.h"
#include "updraft/base/Process.h"
#include "updraft/base/Time.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

// Fact key -> answer. A fact that does not apply to this platform is not in it.
struct UPDRAFT_AGENT_EXPORT Posture
{
    std::map<std::string, PostureFact> facts;
    std::optional<base::TimePoint> bootedAt;

    // As reported: "security.firewall":"on", or "unknown" with "security.firewall.reason"; os.last_boot in seconds before `now`.
    base::Json toJson(base::TimePoint now) const;
};

class UPDRAFT_AGENT_EXPORT PostureCollector
{
public:
    using Cancelled = std::function<bool()>;
    using Exec =
        std::function<base::Process::Outcome(const std::string& program, const std::vector<std::string>& args)>;

    static Posture collect(const Cancelled& cancelled); // blocks: call it off the event loop
    static Exec processExec(Cancelled cancelled);

    // One per OS; the first two take their tools and files from the caller, so they are tested everywhere.
    static Posture mac(const Exec& exec, std::optional<base::TimePoint> bootedAt,
                       base::TimePoint now = base::Time::now());
    static Posture fromRoot(const std::string& root, const Exec& exec); // Linux: "" or a fake tree
    static Posture windows(const Cancelled& cancelled);

    // Runs one tool and reads what it printed; why it could not is the reason.
    using Parse = std::function<PostureFact(const base::Process::Outcome&)>;
    static PostureFact run(const Exec& exec, const std::string& program, const std::vector<std::string>& args,
                           const Parse& parse);

private:
    static PostureFact macUpdates(const Exec& exec, base::TimePoint now);
    static std::optional<base::TimePoint> macBootTime();
};

} // namespace updraft::agent
