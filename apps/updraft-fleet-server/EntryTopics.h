// +--------------------------------------------------------------------------------------------------+
// | File:        EntryTopics.h                                                                       |
// | Description: What a report's entry changes for a console, by its type; the rest are about        |
// |              installs of products.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <vector>

// What a report's entry changes for a console, by its type; the rest are about installs of products.
struct EntryTopics
{
    const char* type;
    std::vector<const char*> lists;
    bool command = false;
    bool installs = false;
};
