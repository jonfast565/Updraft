// +--------------------------------------------------------------------------------------------------+
// | File:        Placer.h                                                                            |
// | Description: One file placed on disk with full journaling.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "StepBytes.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpEnv.h"

#include <cmath>

namespace updraft::uds
{

// One file placed on disk with full journaling. `sha` may be empty (no verification).
class Placer
{
public:
    Placer(OpEnv& env, const std::string& op, const std::string& src, const std::string& dest, const std::string& sha,
           int mode, StepBytes* meter)
        : env(env),
          op(op),
          src(src),
          dest(dest),
          sha(sha),
          mode(mode),
          meter(meter),
          item(Files::fileName(dest))
    {}

    OpOutcome run();

private:
    bool plainFile() const { return Files::isFile(dest) && !Files::isLink(dest); }

    bool install();

    // Real locks: the direct replace failed although the file exists; retry through the rename route.
    bool retryAside(bool existed);

    OpEnv& env;
    const std::string& op;
    const std::string& src;
    const std::string& dest;
    const std::string& sha;
    const int mode;
    StepBytes* meter;
    const std::string item;
    std::string err;
    std::string aside;
    std::int64_t written = 0;
};

} // namespace updraft::uds
