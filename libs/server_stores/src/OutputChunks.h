// +--------------------------------------------------------------------------------------------------+
// | File:        OutputChunks.h                                                                      |
// | Description: The text of commands and installs, as it came in pieces, and what has to be true of |
// |              such a piece.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// The text of commands and installs, as it came in pieces, and what has to be true of such a piece.
class OutputChunks
{
public:
    explicit OutputChunks(updraft::db::Database& db)
        : m_db(db)
    {}

    static constexpr std::size_t kMaxChunk = 20 * 1024;         // a chunk's text (the agent sends at most 16 KiB)
    static constexpr std::int64_t kMaxOutput = 4 * 1024 * 1024; // per command and machine; later chunks are dropped
    static constexpr int kMaxChunksPerPage = 200;
    static bool allOf(const std::string& s, std::size_t min, std::size_t max, bool (*ok)(char));
    static bool validResult(const std::string& machine, const std::string& command, const std::string& outcome,
                            const std::string& code);
    updraft::base::Json page(const std::string& log, const std::string& machine,
                             std::int64_t after) const; // chunks, next, more

private:
    updraft::db::Database& m_db;
};
