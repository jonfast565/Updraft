// +--------------------------------------------------------------------------------------------------+
// | File:        ExternalScript.h                                                                    |
// | Description: The path, hash and size of a shell script that stands in for a vendor's installer   |
// |              in a test.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>

struct ExternalScript
{
    std::string path;
    std::string sha;
    std::int64_t size = 0;
};
