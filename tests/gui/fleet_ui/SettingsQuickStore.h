// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsQuickStore.h                                                                |
// | Description: A secret store in memory that a test can declare lasting or not.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/MemoryStore.h"

#include <QMetaProperty>
#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

struct SettingsQuickStore final : secret_store::MemoryStore
{
    bool lasts = true;

    bool persistent() const override { return lasts; }

    std::string describe() const override { return "the test store"; }
};
