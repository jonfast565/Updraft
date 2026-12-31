// +--------------------------------------------------------------------------------------------------+
// | File:        Measured.h                                                                          |
// | Description: The SHA-256 and size of a downloaded installer.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>

struct Measured
{
    std::string sha256;
    std::int64_t size = 0;
};
