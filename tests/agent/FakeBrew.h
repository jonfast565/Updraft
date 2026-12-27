// +--------------------------------------------------------------------------------------------------+
// | File:        FakeBrew.h                                                                          |
// | Description: brew needs no administrator, so its packages can be tried here.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeApt.h"

#include <filesystem>

using namespace updraft;
namespace fs = std::filesystem;

// brew needs no administrator, so its packages can be tried here.
struct FakeBrew : test::FakeApt
{
    FakeBrew();

    bool has(const std::string& name) const { return fs::exists(path("state." + name)); }
};
