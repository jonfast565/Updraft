// +--------------------------------------------------------------------------------------------------+
// | File:        Skip.h                                                                              |
// | Description: QSKIP: the case (or, from initTestCase, the suite) stops and is reported as         |
// |              skipped, not failed.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <string>

namespace updraft::test
{

// QSKIP: the case (or, from initTestCase, the suite) stops and is reported as skipped, not failed.
class Skip
{
public:
    static void mark(std::string why);
    static bool take(std::string* why = nullptr); // and clear it

private:
    static std::string& skipReason();
    static bool& skipMarked();
};

} // namespace updraft::test
