// +--------------------------------------------------------------------------------------------------+
// | File:        AccountsQuickLasting.h                                                              |
// | Description: A secret store in memory that says it lasts, so the accounts tests may keep keys in |
// |              it.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/MemoryStore.h"

#include <QClipboard>
#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

struct AccountsQuickLasting final : secret_store::MemoryStore
{
    bool persistent() const override { return true; }

    std::string describe() const override { return "the test store"; }
};
