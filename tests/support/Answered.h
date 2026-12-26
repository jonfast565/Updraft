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
    struct Call { std::string program; std::vector<std::string> args; };   // for a test::Process
    static Call yes(const std::string &program, std::vector<std::string> args)
    {
        static const TempDir dir;
        const std::string file = dir.path() + "/yes";
        if (!base::Fs::existsAny(file)) base::Fs::writeFileAtomic(file, "yes\n");
        return from(file, program, std::move(args));
    }
    static base::Process::Outcome run(const std::string &program, std::vector<std::string> args, const std::string &answer)
    {
        const TempDir dir;
        const std::string file = dir.path() + "/answer";
        base::Fs::writeFileAtomic(file, answer);
        const Call c = from(file, program, std::move(args));
        return base::Process::run(c.program, c.args);
    }

private:
    static Call from(const std::string &file, const std::string &program, std::vector<std::string> args)
    {
        args.insert(args.begin(), program);
#ifdef _WIN32
        return {"cmd", {"/d", "/s", "/c", base::Process::windowsCommandLine(args) + " < " + file}};
#else
        args.insert(args.begin(), {"-c", "exec \"$@\" < \"$0\"", file});
        return {"/bin/sh", args};
#endif
    }
};

} // namespace updraft::test
