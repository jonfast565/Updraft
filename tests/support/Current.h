// +--------------------------------------------------------------------------------------------------+
// | File:        Current.h                                                                           |
// | Description: The running case's name (QTest::currentTestFunction).                               |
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

// The running case's name (QTest::currentTestFunction).
class Current
{
public:
    static const char* function();
    static void set(std::string name);

private:
    static std::string& currentName();
};

} // namespace updraft::test
