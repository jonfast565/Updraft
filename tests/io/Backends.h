// +--------------------------------------------------------------------------------------------------+
// | File:        Backends.h                                                                          |
// | Description: The backends a suite runs the cases on; each suite defines these.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Backend.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::test::httpcases
{

using namespace std::chrono_literals;

// The backends a suite runs the cases on; each suite defines these.
class Backends
{
public:
    static std::vector<std::string> names();
    static std::unique_ptr<Backend> make(const std::string& name);
};

} // namespace updraft::test::httpcases
