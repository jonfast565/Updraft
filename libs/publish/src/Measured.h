// +--------------------------------------------------------------------------------------------------+
// | File:        Measured.h                                                                          |
// | Description: A file's size and lower-case SHA-256, streamed.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace updraft::publish
{

// A file's size and lower-case SHA-256, streamed.
struct Measured
{
    std::int64_t size = 0;
    std::string sha256;

    static std::optional<Measured> of(const std::string& path);
};

} // namespace updraft::publish
