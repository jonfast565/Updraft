// +--------------------------------------------------------------------------------------------------+
// | File:        Outcome.h                                                                           |
// | Description: What one exchange produced.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"

#include <string>

namespace updraft::test::httpcases
{

using namespace std::chrono_literals;

// What one exchange produced.
struct Outcome
{
    int status = 0;
    std::string body;
    std::string location;
    std::string xtest;
    std::string url;
    bool done = false;
    bool failed = false;
    base::Error::Kind kind{};
};

} // namespace updraft::test::httpcases
