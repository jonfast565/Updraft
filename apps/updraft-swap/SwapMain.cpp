#include "SwapMain.h"

#include "updraft/base/BuildVersion.h"
#include "updraft/swap/Phase.h"
#include "updraft/swap/Phases.h"
#include "updraft/swap/SwapRunner.h"
#include "updraft/swap/SwapState.h"

#include <algorithm>
#include <iostream>

using namespace updraft::selfswap;

int SwapMain::run(const std::vector<std::string>& args)
{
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

    const auto folder = std::ranges::find(args, "--dir");

    if (folder == args.end() || folder + 1 == args.end())
    {
        std::cerr << "usage: updraft-swap --dir <stateDir>/swap\n";
        return 2;
    }

    const SwapState state = SwapRunner(*(folder + 1)).run();

    std::cerr << "updraft-swap: " << Phases::name(state.phase)
              << (state.error.empty() ? std::string() : ": " + state.error) << "\n";
    return state.phase == Phase::Committed ? 0 : (state.phase == Phase::RolledBack ? 1 : 3);
}
