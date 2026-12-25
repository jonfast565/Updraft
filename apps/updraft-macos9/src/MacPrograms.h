#pragma once
#include "updraft/lite/Programs.h"

#include <Processes.h>

namespace updraft::macos9 {

// The applications that are open, from System 7 on. Each can only be asked to quit: ending one without that could take the whole Mac down,
// as they share their memory.
class MacPrograms : public lite::Programs {
public:
    std::optional<std::vector<lite::Program>> list(const std::vector<std::string> &services) override;
    std::string end(const lite::Program &program, bool force) override;

private:
    static bool next(ProcessSerialNumber *process, lite::Program *out);   // false: that was the last; no id: not one to show
    static bool ours(const ProcessSerialNumber &process);
    static short askToQuit(ProcessSerialNumber process);
};

} // namespace updraft::macos9
