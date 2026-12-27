// +--------------------------------------------------------------------------------------------------+
// | File:        Diag.h                                                                              |
// | Description: The test speaks Qt; these wrap the std rule-language API (UTF-8 text, UTF-16        |
// |              positions) without changing what it checks.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

using namespace std::chrono;

// The test speaks Qt; these wrap the std rule-language API (UTF-8 text, UTF-16 positions) without changing what it
// checks.
struct Diag
{
    int offset = 0;
    int length = 0;
    int line = 1;
    int column = 1;
    std::string message;
};
