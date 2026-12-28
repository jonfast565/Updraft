// +--------------------------------------------------------------------------------------------------+
// | File:        Run.h                                                                               |
// | Description: Process runs for the script: where they start, how long they may take, and how      |
// |              their results read.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpArgs.h"
#include "updraft/uds/OpEnv.h"

#include <climits>

namespace updraft::uds
{

// Process runs for the script: where they start, how long they may take, and how their results read.
class Run
{
    static constexpr std::int64_t kDefaultTimeoutMs = 10 * 60 * 1000;
    static constexpr std::size_t kMaxCapture = 1024 * 1024;

public:
    static std::string workDir(const OpEnv& env)
    {
        const std::string outDir = env.outDir();

        return !outDir.empty() && Files::isDir(outDir) ? outDir : std::string();
    }

    // Output as Qt read it into a variable: valid UTF-8, no leading byte order mark, no trailing line breaks.
    static std::string trimmedNewlines(std::string s)
    {
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
        {
            s.pop_back();
        }

        return base::Text::readUtf8(s);
    }

    static std::int64_t timeoutOf(const OpArgs& a)
    {
        std::int64_t t = 0;

        return base::Text::toInt64(a.flagValue("timeout"), &t) && t > 0 ? t : kDefaultTimeoutMs;
    }

    // The message has always been built with chained arguments, so a %N in the command takes the code.
    static OpOutcome exitedWith(const std::string& cmd, int code)
    {
        return OpOutcome::fail(base::Text::qtArg("'" + cmd + "' exited with code %2", std::to_string(code)));
    }

    // Runs to completion (or timeout / cancel). Output is only collected when `capture` is set; stderr is discarded.
    static OpOutcome process(OpEnv& env, const std::string& cmd, std::int64_t timeoutMs, bool capture, int* exitCode,
                             std::string* output);

private:
    static base::Process::Options options(OpEnv& env, std::int64_t timeoutMs, bool capture);
};

} // namespace updraft::uds
