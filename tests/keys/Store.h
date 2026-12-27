// +--------------------------------------------------------------------------------------------------+
// | File:        Store.h                                                                             |
// | Description: A secret store in memory that can refuse, fill up, keep entries stuck or forget to  |
// |              last.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/MemoryStore.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace updraft;

struct Store final : secret_store::MemoryStore
{
    bool refuse = false;
    bool full = false;
    bool lasts = true;
    int reads = 0;
    bool stuck = false; // nothing can be removed

    bool remove(const std::string& name) override { return !stuck && MemoryStore::remove(name); }

    Answer read(const std::string& name) override
    {
        ++reads;
        return refuse ? Answer{ std::nullopt, true } : MemoryStore::read(name);
    }

    bool keep(const std::string& name, const std::string& secret, const std::string& label) override
    {
        return !full && MemoryStore::keep(name, secret, label);
    }

    bool persistent() const override { return lasts; }

    std::string describe() const override { return "the test store"; }
};
