// +--------------------------------------------------------------------------------------------------+
// | File:        Table.h                                                                             |
// | Description: The class Table                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Detours.h"

#include <map>
#include <mutex>

namespace updraft::io
{

struct Table
{
    std::mutex lock;
    std::map<std::string, Detours::Way> ways;

    static Table& get()
    {
        static Table table;

        return table;
    }
};

} // namespace updraft::io
