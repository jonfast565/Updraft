#pragma once
#include "updraft/base/Export.h"

#include <string>
#include <vector>

namespace updraft::base {

// Running one program as the administrator, after the system asked the person here: pkexec on Linux, the administrator prompt of osascript
// on a Mac, "runas" on Windows. It blocks for as long as they take. Arguments can be read by others on this computer: never a secret.
class UPDRAFT_BASE_EXPORT Elevated {
public:
    struct Result {
        bool ran = false;                 // false: `why` says whether they said no, or there is no way to ask
        bool declined = false;
        int exitCode = -1;
        std::string output, why;          // output: not on Windows, where the program has no way to say anything back
    };
    static bool isElevated();
    // `forward`: what it prints goes where this program's does, and `output` stays empty (Linux). `prompt`: what for (Mac).
    static Result run(const std::string &program, const std::vector<std::string> &args, bool forward = false, const std::string &prompt = {});

private:
    static Result helper(const std::string &program, const std::vector<std::string> &args, bool forward);
};

} // namespace updraft::base
