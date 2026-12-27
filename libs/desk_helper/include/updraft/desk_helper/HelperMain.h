// +--------------------------------------------------------------------------------------------------+
// | File:        HelperMain.h                                                                        |
// | Description: The program around a DeskHelper: `updraft-desk --socket NAME`, on a Mac `updraft    |
// |              --unattended ...`.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk_helper/DeskHelper.h"

#include <string>
#include <vector>

namespace updraft::desk_helper
{

// The program around a DeskHelper: `updraft-desk --socket NAME`, on a Mac `updraft --unattended ...`. The pass never
// stands on the command line, where others could read it: it comes in the environment, or on a Mac in a file only this
// user may read.
class UPDRAFT_DESK_HELPER_EXPORT HelperMain
{
public:
    static int run(const std::vector<std::string>& args);
    static constexpr const char* kPass = "UPDRAFT_DESK_PASS";

private:
    static int session(DeskHelper::Options options);
    static std::string pass(const std::string& file);
    static void watchSignals();
};

} // namespace updraft::desk_helper
