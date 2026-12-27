// updraft-swap: finishes an agent self-update (see updraft/swap/Swap.h). Run by the agent from <stateDir>/swap/ with
// `--dir <stateDir>/swap`; running it again on the same directory resumes an interrupted swap.
#include "SwapMain.h"
#include "updraft/base/Process.h"

int main(int argc, char** argv)
{
    return SwapMain::run(updraft::base::Process::arguments(argc, argv));
}
