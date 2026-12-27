// +--------------------------------------------------------------------------------------------------+
// | File:        Result.h                                                                            |
// | Description: RAII for PGresult.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <libpq-fe.h>
#include <cstdlib>
#include <cstring>

namespace updraft::db
{

// RAII for PGresult.
struct Result
{
    PGresult* r = nullptr;

    explicit Result(PGresult* p)
        : r(p)
    {}

    Result(const Result&) = delete;
    Result& operator=(const Result&) = delete;

    ~Result() { PQclear(r); }
};

} // namespace updraft::db
