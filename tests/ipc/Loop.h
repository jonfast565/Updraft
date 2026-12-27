// +--------------------------------------------------------------------------------------------------+
// | File:        Loop.h                                                                              |
// | Description: A reactor and a way to run it until something holds.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Reactor.h"

#include <cstring>

using namespace updraft;
using namespace std::chrono_literals;

namespace updraft::test::ipc_cases
{

// A reactor and a way to run it until something holds.
class Loop
{
public:
    virtual ~Loop() = default;
    virtual io::Reactor& reactor() = 0;
    virtual void runUntil(const std::function<bool()>& done, int ms) = 0;
};

} // namespace updraft::test::ipc_cases

using namespace updraft::test::ipc_cases;
