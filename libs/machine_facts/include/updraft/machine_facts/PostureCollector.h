// +--------------------------------------------------------------------------------------------------+
// | File:        PostureCollector.h                                                                  |
// | Description: Reads the machine's protection settings for compliance, without elevation or        |
// |              changing anything.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/base/Time.h"
#include "updraft/machine_facts/Export.h"
#include "updraft/machine_facts/Posture.h"
#include "updraft/machine_facts/PostureFact.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

// The machine's protection settings, for compliance rules (report.posture, off by default: they tell an attacker where
// to aim). It only reads: tools run by absolute path with fixed arguments, a time limit and an output limit, never
// through a shell, never elevated and never asking for a password. What it may not read is unknown (permission).

namespace updraft::agent
{

class UPDRAFT_MACHINE_FACTS_EXPORT PostureCollector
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
    static bool refused(const base::Process::Outcome& o);

    static std::map<std::string, PostureFact> macTools(const Exec& exec);
    static PostureFact macUpdates(const Exec& exec, base::TimePoint now);
    static std::optional<base::TimePoint> macBootTime();
};

} // namespace updraft::agent
