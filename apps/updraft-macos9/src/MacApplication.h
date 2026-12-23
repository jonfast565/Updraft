#pragma once
#include "updraft/lite/Host.h"

#include <Files.h>
#include <string>

namespace updraft::macos9 {

// A vendor's installer, unpacked from its MacBinary file and opened. Mac OS 9 does not say how it ends.
class MacApplication {
public:
    static lite::RunResult open(const lite::RunRequest &request);

private:
    static std::string unpack(const std::string &from, const FSSpec &to);   // "" when it is ready to open
};

} // namespace updraft::macos9
