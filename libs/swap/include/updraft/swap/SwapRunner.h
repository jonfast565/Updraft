// +--------------------------------------------------------------------------------------------------+
// | File:        SwapRunner.h                                                                        |
// | Description: Carries an agent self-update from its recorded step to the end, rolling back if the |
// |              new agent never confirms.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/swap/Export.h"
#include "updraft/swap/Phase.h"
#include "updraft/swap/SwapDir.h"
#include "updraft/swap/SwapFaults.h"
#include "updraft/swap/SwapPlan.h"
#include "updraft/swap/SwapState.h"

#include <string>
#include <vector>

namespace updraft::selfswap
{

class UPDRAFT_SWAP_EXPORT SwapRunner
{
public:
    explicit SwapRunner(std::string dir)
        : m_dir(std::move(dir))
    {}

    void setFaults(const SwapFaults& f) { m_faults = f; }

    // Drives the swap from the recorded phase to a terminal one (or until a fault hook stops it). Returns the final
    // state.
    SwapState run();

private:
    static bool isTrusted(const std::string& p, std::string* why);

    bool record(SwapState& s, Phase p);
    void runCommand(const std::vector<std::string>& cmd, SwapState& s, const char* what);
    void rollBack(SwapState& s, const SwapPlan& plan);
    bool trusted(SwapState* refused) const;
    // One step from the recorded phase; false when the run ends (terminal, a fault hook, or no record could be
    // written).
    bool step(SwapState& s, const SwapPlan& plan);
    bool waitForAgent(SwapState& s, const SwapPlan& plan); // to end
    bool waitAndInstall(SwapState& s, const SwapPlan& plan);
    bool installPackage(SwapState& s, const SwapPlan& plan); // by Windows Installer
    void putPackageBack(SwapState& s, const SwapPlan& plan);
    bool startAndConfirm(SwapState& s, const SwapPlan& plan);
    SwapDir m_dir;
    SwapFaults m_faults;
};

} // namespace updraft::selfswap
