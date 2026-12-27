// +--------------------------------------------------------------------------------------------------+
// | File:        Main.h                                                                              |
// | Description: The entry point the mains share; a suite with its own main() (to set TZ first, say) |
// |              calls it.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>

namespace updraft::test
{

// The entry point the mains share; a suite with its own main() (to set TZ first, say) calls it.
class Main
{
public:
    static int run(int argc, char** argv);
};

} // namespace updraft::test
