// +--------------------------------------------------------------------------------------------------+
// | File:        KeeperTask.h                                                                        |
// | Description: "!RunImage -keep": a task without icon or window that opens Updraft again when it   |
// |              is gone (legacy::Keeper).                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::riscos
{

// "!RunImage -keep": a task without icon or window that opens Updraft again when it is gone (legacy::Keeper).
class KeeperTask
{
public:
    static constexpr const char* kSwitch = "-keep";
    static constexpr const char* kName = "Updraft Keeper";

    static void join(); // starts one, when there is none
    static int run();

private:
    static void open(const std::string& words);
};

} // namespace updraft::riscos
