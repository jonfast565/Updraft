// +--------------------------------------------------------------------------------------------------+
// | File:        OperationDesk.h                                                                     |
// | Description: Where the file operations of a machine are asked for and watched, whoever does      |
// |              them.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/FileBook.h"
#include "updraft/files/Operation.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::files
{

// Where the file operations of a machine are asked for and watched, whoever does them.
class OperationDesk
{
public:
    virtual ~OperationDesk() = default;

    virtual std::uint64_t add(Operation op) = 0; // its number; 0: there are too many
    // false: there is none that this can be done to
    virtual bool pause(std::uint64_t number) = 0;
    virtual bool resume(std::uint64_t number) = 0;
    virtual bool remove(std::uint64_t number) = 0;
    virtual void back(const std::string& account) = 0; // somebody is connected again

    virtual std::vector<FileBook::Row> rows(std::uint64_t since = 0) const = 0; // that changed after this revision
    virtual std::uint64_t revision() const = 0;
};

} // namespace updraft::files
