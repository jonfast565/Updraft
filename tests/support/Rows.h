// +--------------------------------------------------------------------------------------------------+
// | File:        Rows.h                                                                              |
// | Description: Rows of a data-driven case: `_data()` declares columns and adds rows, the case      |
// |              reads its row's values by name.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <doctest/doctest.h>

#include <any>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace updraft::test
{

// Rows of a data-driven case: `_data()` declares columns and adds rows, the case reads its row's values by name.
class Rows
{
public:
    class Row
    {
    public:
        template <typename T>
        Row& operator<<(T&& value)
        {
            m_values->push_back(std::any(std::decay_t<T>(std::forward<T>(value))));
            return *this;
        }

        explicit Row(std::vector<std::any>* values)
            : m_values(values)
        {}

    private:
        std::vector<std::any>* m_values;
    };

    struct Entry
    {
        std::string tag;
        std::vector<std::any> values;
    };

    struct Table
    {
        std::vector<std::string> columns;
        std::vector<Entry> rows;
    };

    static void column(std::string name) { current().columns.push_back(std::move(name)); }

    static Row newRow(std::string tag);

    template <typename T>
    static T fetch(std::string_view column)
    {
        const std::any* found = find(column);

        REQUIRE_MESSAGE(found, "no data column '" << std::string(column) << "'");

        const T* result = std::any_cast<T>(found);

        REQUIRE_MESSAGE(result, "data column '" << std::string(column) << "' does not hold this type");
        return *result;
    }

    static Table& local();
    static Table& global();
    static void collectGlobal(bool on); // while initTestCase_data() runs, rows go to the global table
    static void select(const Entry* globalRow, const Entry* localRow);
    static std::string currentTag();

private:
    static const std::any* valueIn(const Rows::Table& t, const Rows::Entry* row, std::string_view column);

    static Table& current();
    static const std::any* find(std::string_view column);
};

} // namespace updraft::test
