// +--------------------------------------------------------------------------------------------------+
// | File:        PosixFiles.h                                                                        |
// | Description: Files on macOS, Linux and Haiku, whose names are bytes.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FileCalls.h"

#include <string>

namespace updraft::base
{

// Files on macOS, Linux and Haiku, whose names are bytes.
class PosixFiles : public FileCalls
{
public:
    std::filesystem::path path(const std::string& utf8) const override;
    std::string utf8(const std::filesystem::path& p) const override;
    std::optional<std::string> read(const std::string& path, std::size_t maxBytes, std::string* err) const override;
    std::optional<std::string> readRegular(const std::string& path, std::size_t maxBytes,
                                           std::string* err) const override;
    std::optional<std::string> readPrefix(const std::string& path, std::size_t n) const override;
    void replace(const std::filesystem::path& from, const std::filesystem::path& to,
                 std::error_code& ec) const override;
};

} // namespace updraft::base
