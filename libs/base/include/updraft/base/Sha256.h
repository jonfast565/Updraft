// +--------------------------------------------------------------------------------------------------+
// | File:        Sha256.h                                                                            |
// | Description: Streaming SHA-256 for data that does not fit in memory.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

// Streaming SHA-256 for data that does not fit in memory.
class UPDRAFT_BASE_EXPORT Sha256
{
public:
    Sha256();
    ~Sha256();
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    void add(std::string_view data);
    std::string finish(); // raw 32 bytes; the hasher is spent afterwards

    // The digest of a whole file (raw 32 bytes) and its size; nullopt when it cannot be read.
    static std::optional<std::string> file(const std::string& path, std::int64_t* size = nullptr);

private:
    struct State;
    std::unique_ptr<State> d;
};

} // namespace updraft::base
