// +--------------------------------------------------------------------------------------------------+
// | File:        KeeperApp.h                                                                         |
// | Description: The keeper, a small application without a window, as the client and its installer   |
// |              see it: it opens the client again when that is gone.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <optional>
#include <string>

#include <Files.h>
#include <Processes.h>

namespace updraft::macos9
{

// The keeper, a small application without a window, as the client and its installer see it: it opens the client again
// when that is gone. System 6 has nobody who could open it.
class KeeperApp
{
public:
    static constexpr const char* kName = "Updraft Keeper";
    static constexpr OSType kCreator = 'UpKp';

    static std::optional<ProcessSerialNumber> running(OSType creator); // an open application by its creator
    static std::string alias(const char* name); // where Startup Items has it, "" = this system starts nothing by itself

    static void join(const std::string& folder);          // opens it, and sees to it that it starts as the client does
    static void leave();                                  // asks it to quit, and waits a little
    static std::string settle(const std::string& folder); // into Startup Items: "" or why not
};

} // namespace updraft::macos9
