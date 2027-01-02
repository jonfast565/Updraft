// +--------------------------------------------------------------------------------------------------+
// | File:        MacPrograms.h                                                                       |
// | Description: The applications that are open, from System 7 on.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Program.h"
#include "updraft/legacy/Programs.h"

#include <Processes.h>

namespace updraft::macos9
{

// The applications that are open, from System 7 on. Each can only be asked to quit: ending one without that could take
// the whole Mac down, as they share their memory.
class MacPrograms : public legacy::Programs
{
public:
    std::optional<std::vector<legacy::Program>> list(const std::vector<std::string>& services) override;
    std::string end(const legacy::Program& program, bool force) override;

    static bool ours(const ProcessSerialNumber& process); // this program itself
    static short askToQuit(ProcessSerialNumber process);

private:
    static bool next(ProcessSerialNumber* process,
                     legacy::Program* out); // false: that was the last; no id: not one to show
};

} // namespace updraft::macos9
