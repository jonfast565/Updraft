// +--------------------------------------------------------------------------------------------------+
// | File:        PackageJob.h                                                                        |
// | Description: One packages command run to the end, with its output and a result checked against   |
// |              installed versions.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// One packages command (or package-product install) run to the end on the caller's thread: the tool's output as
// chunks, and a result the agent found out for itself by asking for the installed versions before and after.

#include "updraft/agent/Export.h"
#include "updraft/agent/OsUpdates.h"
#include "updraft/agent/OutputChunker.h"
#include "updraft/agent/PackageManager.h"
#include "updraft/agent/ScriptRunner.h"
#include "updraft/fleet/Packages.h"

#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT PackageJob
{
public:
    struct Options
    {
        PackageManager::Kind kind = PackageManager::Kind::Apt;
        std::vector<std::string> dirs;        // "" = the backend's own folders (PackageManager::toolDirs); tests set it
        OsUpdates::Os os = OsUpdates::here(); // whose own updates system-update means
        std::map<std::string, std::string> windows; // UPDRAFT_WU_* values for the Windows Update scripts
        int timeoutMs = 30 * 60 * 1000;
        bool downgrade = false;               // a rollback: going back to an older version is allowed
        bool refreshFirst = false;            // "latest": the repositories' lists are refreshed first
        std::vector<std::string> healthCheck; // run after a good install; failing it fails the job (code health)
        int healthCheckTimeoutMs = 60000;
        std::set<std::string> ours; // packages whose hold is the agent's own: only these may be lifted
        std::set<std::string> pin;  // to be held once this is done
        bool holdsOnly = false;     // nothing is installed: only the holds change
        const std::atomic<bool>* cancel = nullptr;
        ScriptRunner::Options output; // onChunk, maxOutput and lastSeq for the command's output
    };

    struct Result
    {
        std::string outcome; // applied | failed
        std::string
            // "" | exit | timeout | locked | missing | health | cancelled | start | restart-needed | output |
            // not-offered | managed | takes-along (a removal would take others with it: `detail` names them) |
            // held-here (a person holds it at its version) | no-holds (what `detail` names is missing for that)
            code;
        std::string detail;
        std::map<std::string, std::string> versions; // name -> version installed after ("" = not installed)
        std::int64_t seq = 0;                        // the last output number sent
        std::map<std::string, std::string> before;   // of a removal: name -> version it had
        std::optional<std::set<std::string>> held;   // which of them are held now; nothing when that isn't known
    };

    static Result run(const fleet::Packages& packages, const Options& options);
    // The installed version of one package: "" when not installed, nullopt when the tool cannot say.
    static std::optional<std::string> installed(PackageManager::Kind kind, const std::string& name,
                                                const std::vector<std::string>& dirs);
    // a < b by the package manager's own rules; nullopt when it cannot tell.
    static std::optional<bool> older(PackageManager::Kind kind, const std::string& a, const std::string& b,
                                     const std::vector<std::string>& dirs);

private:
    struct Step
    {
        base::Process::Outcome outcome;
        bool missingTool = false;
        std::string errorTail; // the last of its error output, to tell a lock from other failures
        std::string outputTail;
    };

    using Versions = std::map<std::string, std::string>;

    static void perform(const fleet::Packages& asked, const Options& options, OutputChunker* out, Result* result,
                        Versions* before);
    static void withHolds(const fleet::Packages& asked, const Options& options, OutputChunker* out, Result* result,
                          Versions* before);
    static std::vector<PackageManager::Argv> steps(fleet::Packages::Op op, const fleet::Packages& packages,
                                                   const Options& options, bool byName);
    static std::string shown(const PackageManager::Argv& argv);
    static base::Process::Options quiet();
    static base::Environment macEnvironment();

    // `answer`: what to tell a tool that asks; it then may print only what fits into Step::outputTail.
    static Step exec(const PackageManager::Argv& argv, const Options& o, OutputChunker* out,
                     const std::string& answer = {});
    static Step execute(const std::string& program, const std::vector<std::string>& args, const base::Environment& env,
                        const Options& o, OutputChunker* out, const std::string& answer = {});
    static fleet::Packages onlyInstalled(const fleet::Packages& p, const Options& o, OutputChunker* out, Result* r);
    static bool goesAlone(const Versions& asked, const Options& o, OutputChunker* out, Result* r);
    static void upgradeByWinget(const fleet::Packages& p, const Options& o, OutputChunker* out, Result* r);
    static void updateMac(const Options& options, OutputChunker* out, Result* result);
    // `args`: what softwareupdate was asked for; `items`: what is still listed after it.
    static void tellMac(const std::vector<OsUpdates::MacItem>& items, const std::vector<std::string>& args,
                        OutputChunker* out, Result* result);
    static std::optional<std::vector<OsUpdates::MacItem>> macWaiting(const std::string& program, const Options& o,
                                                                     OutputChunker* out, Result* r);
    static std::optional<std::string> windowsSays(const char* script, std::map<std::string, std::string> values,
                                                  const Options& o, OutputChunker* out, Result* r);
    static void updateWindows(const fleet::Packages& packages, const Options& options, OutputChunker* out,
                              Result* result);
    static std::optional<OsUpdates::WindowsResult> windowsDid(const std::string& said, Result* result);
    static void holdOnWindows(const fleet::Packages& p, const Options& o, OutputChunker* out, Result* r);
    static bool failed(const Step& s, PackageManager::Kind kind, Result* r);
    static void countWaiting(const Options& o, OutputChunker* out, Result* r);
    static void verify(const fleet::Packages& p, const Options& o, Result* r);
    static void healthCheck(const Options& o, OutputChunker* out, Result* r);
};

} // namespace updraft::agent
