// +--------------------------------------------------------------------------------------------------+
// | File:        MacPrograms.h                                                                       |
// | Description: The applications that whoever sits there has open.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Program.h"
#include "updraft/legacy/Programs.h"

#include <map>

#import <Cocoa/Cocoa.h>

namespace updraft::macosx
{

// The applications that whoever sits there has open. What runs without a window or a place in the Dock isn't listed.
class MacPrograms : public legacy::Programs
{
public:
    std::optional<std::vector<legacy::Program>> list(const std::vector<std::string>& services) override;
    std::string end(const legacy::Program& program, bool force) override;

private:
    struct Process
    {
        std::string started;
        std::int64_t bytes = -1;
    };

    static std::map<int, Process> own();             // this person's processes; without them nothing is known
    static bool ofSystem(NSDictionary* application); // without which nobody could go on, and Updraft
    static bool ask(int process);
};

} // namespace updraft::macosx
