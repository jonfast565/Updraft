// updraft-swap: finishes an agent self-update (see updraft/swap/Swap.h). Run by the agent from <stateDir>/swap/ with
// `--dir <stateDir>/swap`; running it again on the same directory resumes an interrupted swap.
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Process.h"
#include "updraft/swap/Phase.h"
#include "updraft/swap/Phases.h"
#include "updraft/swap/SwapRunner.h"
#include "updraft/swap/SwapState.h"

#include <algorithm>
#include <iostream>

int main(int argc, char** argv)
{
    using namespace updraft::selfswap;
    const std::vector<std::string> args = updraft::base::Process::arguments(argc, argv);

    if (std::ranges::find(args, "--help") != args.end())
    {
        std::cout << "usage: updraft-swap --dir <stateDir>/swap\n";
        return 0;
    }

    if (std::ranges::find(args, "--version") != args.end())
    {
        std::cout << updraft::base::BuildVersion::line("updraft-swap") << "\n";
        return 0;
    }

    const auto it = std::ranges::find(args, "--dir");

    if (it == args.end() || it + 1 == args.end())
    {
        std::cerr << "usage: updraft-swap --dir <stateDir>/swap\n";
        return 2;
    }

    const SwapState state = SwapRunner(*(it + 1)).run();
    std::cerr << "updraft-swap: " << Phases::name(state.phase)
              << (state.error.empty() ? std::string() : ": " + state.error) << "\n";
    return state.phase == Phase::Committed ? 0 : (state.phase == Phase::RolledBack ? 1 : 3);
}
