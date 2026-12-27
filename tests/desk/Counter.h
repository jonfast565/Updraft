// +--------------------------------------------------------------------------------------------------+
// | File:        Counter.h                                                                           |
// | Description: Counts the bytes and messages of a remote desktop benchmark.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

struct Counter
{
    std::atomic<std::uint64_t> bytes{ 0 };
    std::atomic<std::uint64_t> messages{ 0 };
};
