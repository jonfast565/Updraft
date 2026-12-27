// +--------------------------------------------------------------------------------------------------+
// | File:        ValueTable.h                                                                        |
// | Description: One line per machine as a table, when every machine that ran printed a single line, |
// |              or every one a JSON object.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Report.h"
#include "updraft/results/TextStore.h"

namespace updraft::results
{

// One line per machine as a table, when every machine that ran printed a single line, or every one a JSON object.
struct UPDRAFT_RESULTS_EXPORT ValueTable
{
    std::vector<std::string> columns; // {"Value"}, or the objects' keys in the order first seen

    struct Entry
    {
        std::size_t row;                 // into Report::rows
        std::vector<std::string> values; // one per column, "" where the object has no such key
    };

    std::vector<Entry> entries;
    static constexpr std::size_t kMaxValue = 4096;
    static constexpr std::size_t kMaxColumns = 40;

    // nullopt when some output is something else, cut short or missing.
    static std::optional<ValueTable> of(const Report& r, const std::vector<std::size_t>& which, const TextStore& texts);

private:
    static bool isWhole(const Row& row, const TextStore& texts);
    static void addColumns(const base::Json& object, std::vector<std::string>* columns);
    static std::string valueOf(const base::Json& object, const std::string& column);
};

} // namespace updraft::results
