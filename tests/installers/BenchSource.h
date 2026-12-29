// +--------------------------------------------------------------------------------------------------+
// | File:        BenchSource.h                                                                       |
// | Description: A setup program in memory.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/SetupSource.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace plain = updraft::plain_setup;

// A setup program in memory.
class BenchSource : public plain::SetupSource
{
public:
    explicit BenchSource(std::string bytes)
        : bytes(std::move(bytes))
    {}

    std::string bytes;

    std::int64_t size() const override { return std::int64_t(bytes.size()); }

    std::optional<std::string> read(std::int64_t at, std::size_t count) override
    {
        return at >= 0 && std::size_t(at) <= bytes.size() && count <= bytes.size() - std::size_t(at)
                   ? std::optional(bytes.substr(std::size_t(at), count))
                   : std::nullopt;
    }
};
