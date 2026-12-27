// updraft-desk: shows and controls this machine's screen for one session, without anybody there. Only the agent starts
// it.
#include "updraft/desk_helper/HelperMain.h"

int main(int argc, char** argv)
{
    return updraft::desk_helper::HelperMain::run({ argv + 1, argv + argc });
}
