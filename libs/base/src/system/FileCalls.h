// +--------------------------------------------------------------------------------------------------+
// | File:        FileCalls.h                                                                         |
// | Description: How a system reads files and writes their names.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

namespace updraft::base
{

// How a system reads files and writes their names.
class FileCalls
{
public:
    FileCalls() = default;
    FileCalls(const FileCalls&) = delete;
    FileCalls& operator=(const FileCalls&) = delete;
    virtual ~FileCalls() = default;

    virtual std::filesystem::path path(const std::string& utf8) const = 0;
    virtual std::string utf8(const std::filesystem::path& p) const = 0; // '/' between its parts

    virtual std::optional<std::string> read(const std::string& path, std::size_t maxBytes, std::string* err) const = 0;
    // Only a file: a pipe or a device could hold whoever reads it up.
    virtual std::optional<std::string> readRegular(const std::string& path, std::size_t maxBytes,
                                                   std::string* err) const = 0;
    virtual std::optional<std::string> readPrefix(const std::string& path, std::size_t n) const = 0;

    virtual void replace(const std::filesystem::path& from, const std::filesystem::path& to,
                         std::error_code& ec) const = 0;
};

} // namespace updraft::base
