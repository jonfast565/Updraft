// +--------------------------------------------------------------------------------------------------+
// | File:        Compl.h                                                                             |
// | Description: The completions the rule editor offers and the length of the prefix they replace.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

using namespace std::chrono;

struct Compl
{
    std::vector<std::string> items;
    int prefixLength = 0;
};
