// +--------------------------------------------------------------------------------------------------+
// | File:        TrapScripts.h                                                                       |
// | Description: Short scripts aimed at the runtime's text rules: numbers, comparisons, loops,       |
// |              expansion, text files and paths with characters beyond ASCII.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <doctest/doctest.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// Short scripts aimed at the runtime's text rules: numbers, comparisons, loops, expansion, text files and paths with
// characters beyond ASCII. They run on every target the compiler knows.
class TrapScripts
{
public:
    static std::vector<std::string> all();

private:
    static std::vector<std::string> values();

    static std::string quoted(const std::string& v) { return '"' + v + '"'; }

    static std::vector<std::string> bodies();
};
