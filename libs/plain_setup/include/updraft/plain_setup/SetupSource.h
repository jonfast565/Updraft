// +--------------------------------------------------------------------------------------------------+
// | File:        SetupSource.h                                                                       |
// | Description: A file that is read at any place: the setup program itself.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace updraft::plain_setup
{

// A file that is read at any place: the setup program itself.
class SetupSource
{
public:
    virtual ~SetupSource() = default;
    virtual std::int64_t size() const = 0;
    virtual std::optional<std::string> read(std::int64_t at, std::size_t count) = 0; // all of it, or nullopt
};

} // namespace updraft::plain_setup
