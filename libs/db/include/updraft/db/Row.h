// +--------------------------------------------------------------------------------------------------+
// | File:        Row.h                                                                               |
// | Description: One result row.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Export.h"

#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace updraft::db
{

using Blob = std::vector<std::uint8_t>;
using Value = std::variant<std::monostate, std::int64_t, double, std::string, Blob>;
using Params = std::vector<Value>;

// One result row. Accessors convert leniently (a number read as text, a numeric string read as a number); NULL
// reads as the default.
class UPDRAFT_DB_EXPORT Row
{
public:
    Row(std::shared_ptr<const std::vector<std::string>> columns, std::vector<Value> values)
        : m_columns(std::move(columns)),
          m_values(std::move(values))
    {}

    std::size_t size() const { return m_values.size(); }

    bool isNull(std::size_t i) const;
    std::int64_t integer(std::size_t i, std::int64_t def = 0) const;
    double real(std::size_t i, double def = 0) const;
    std::string text(std::size_t i) const;
    Blob blob(std::size_t i) const;

    const Value& value(std::size_t i) const { return m_values.at(i); }

    // Column index by name, or -1.
    int indexOf(const std::string& name) const;

private:
    std::shared_ptr<const std::vector<std::string>> m_columns;
    std::vector<Value> m_values;
};

using Rows = std::vector<Row>;

} // namespace updraft::db
