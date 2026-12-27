// +--------------------------------------------------------------------------------------------------+
// | File:        SessionQuickLasting.h                                                               |
// | Description: A store that says it lasts, still only in memory.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/MemoryStore.h"

#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

// A store that says it lasts, still only in memory.
struct SessionQuickLasting final : secret_store::MemoryStore
{
    bool persistent() const override { return true; }

    std::string describe() const override { return "the test store"; }
};
