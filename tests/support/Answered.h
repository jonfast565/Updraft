#pragma once
// Runs a program and answers what it asks on its standard input (base::Process gives a child none).
#include "Files.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"

#include <string>
#include <vector>

namespace updraft::test {

class Answered {
public:
    static base::Process::Outcome run(const std::string &program, std::vector<std::string> args, const std::string &answer)
    {
        TempDir dir;
        const std::string file = dir.path() + "/answer";
        base::Fs::writeFileAtomic(file, answer);
        args.insert(args.begin(), program);
#ifdef _WIN32
        return base::Process::run("cmd", {"/d", "/s", "/c", base::Process::windowsCommandLine(args) + " < " + file});
#else
        args.insert(args.begin(), {"-c", "exec \"$@\" < \"$0\"", file});
        return base::Process::run("/bin/sh", args);
#endif
    }
};

} // namespace updraft::test
