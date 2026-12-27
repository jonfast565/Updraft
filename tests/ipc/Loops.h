// +--------------------------------------------------------------------------------------------------+
// | File:        Loops.h                                                                             |
// | Description: The reactors a suite runs the cases on; each suite defines these.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Loop.h"

#include <memory>
#include <string>
#include <vector>

using namespace updraft;
using namespace std::chrono_literals;

namespace updraft::test::ipc_cases
{

// The reactors a suite runs the cases on; each suite defines these.
class Loops
{
public:
    static std::vector<std::string> names();
    static std::unique_ptr<Loop> make(const std::string& name);
};

} // namespace updraft::test::ipc_cases

using namespace updraft::test::ipc_cases;
