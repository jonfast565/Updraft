// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleCoreStore.h                                                                  |
// | Description: A secret store in memory that counts reads and can be told to refuse them.          |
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

struct ConsoleCoreStore final : secret_store::MemoryStore
{
    bool refuse = false;
    int reads = 0;

    Answer read(const std::string& name) override
    {
        ++reads;
        return refuse ? Answer{ std::nullopt, true } : MemoryStore::read(name);
    }

    bool persistent() const override { return true; }

    std::string describe() const override { return "the test store"; }
};
