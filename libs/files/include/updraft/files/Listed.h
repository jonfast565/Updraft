// +--------------------------------------------------------------------------------------------------+
// | File:        Listed.h                                                                            |
// | Description: An operation of a machine's queue as people are shown it: one of its paths and how  |
// |              many there are.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/files/Export.h"
#include "updraft/files/FileBook.h"
#include "updraft/files/Operation.h"

#include <cstdint>
#include <string>

namespace updraft::files
{

// An operation of a machine's queue as people are shown it: one of its paths and how many there are.
struct UPDRAFT_FILES_EXPORT Listed
{
    std::uint64_t number = 0;
    Operation::Kind kind = Operation::Kind::Get;
    FileBook::State state = FileBook::State::Waiting;
    std::string path; // the first
    std::uint32_t paths = 1;
    std::string to;
    std::string by;
    std::string command;
    bool mine = false; // of whoever is told
    std::string code;
    std::string detail;
    std::uint64_t waitsFor = 0;
    std::uint64_t speed = 0;
    Progress progress;
    std::int64_t asked = 0; // milliseconds since 1970
    std::int64_t changed = 0;

    static Listed of(const FileBook::Row& row, const std::string& account);

    bool over() const { return state >= FileBook::State::Done; }

    int thousandths() const;          // how far it is; -1 while that isn't known
    std::int64_t secondsLeft() const; // -1: not known

    base::Json toJson() const;
    static std::optional<Listed> read(const base::Json& json);
};

} // namespace updraft::files
