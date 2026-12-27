// +--------------------------------------------------------------------------------------------------+
// | File:        Item.h                                                                              |
// | Description: The class Item                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>

namespace updraft::pkg
{

namespace fs = std::filesystem;

struct Item
{
    std::string rel;
    fs::path abs;
    bool dir;
    std::int64_t size;
    int mode;
};

} // namespace updraft::pkg
