// +--------------------------------------------------------------------------------------------------+
// | File:        SealedQuickLasting.h                                                                |
// | Description: A secret store in memory that says it lasts, for the sealed script tests.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/MemoryStore.h"

#include <cstring>
#include <doctest/doctest.h>
#include <cmath>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

struct SealedQuickLasting final : secret_store::MemoryStore
{
    bool persistent() const override { return true; }
};
