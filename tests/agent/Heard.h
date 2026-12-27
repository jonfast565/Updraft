// +--------------------------------------------------------------------------------------------------+
// | File:        Heard.h                                                                             |
// | Description: Gathers what reading a machine's log hands back: lines, past entries and how far it |
// |              got.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/LogLine.h"
#include "updraft/manage/Machine.h"

#include <doctest/doctest.h>

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace updraft;
using namespace updraft::manage;

struct Heard
{
    std::vector<LogLine> lines;
    std::vector<std::string> past;
    std::size_t before = 0;
    std::atomic<bool> stop{ false };
    std::vector<std::int64_t> reached;
    std::size_t enoughAt = 0; // told so after that many reports of how far it is; 0 = never

    Machine::Sink sink();
};
