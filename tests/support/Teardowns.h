// +--------------------------------------------------------------------------------------------------+
// | File:        Teardowns.h                                                                         |
// | Description: Run at exit by the test main: suites tear down (cleanupTestCase, then the           |
// |              destructor) after every case ran.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

namespace updraft::test
{

// Run at exit by the test main: suites tear down (cleanupTestCase, then the destructor) after every case ran.
class Teardowns
{
public:
    static void add(std::function<void()> f);
    static void run();

private:
    static std::vector<std::function<void()>>& teardowns();
};

} // namespace updraft::test
