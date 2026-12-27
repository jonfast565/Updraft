#include "Rows.h"

#include "RowState.h"

#include <cstdlib>

namespace updraft::test
{

namespace
{

RowState& rows()
{
    static RowState s;
    return s;
}

}

const std::any* Rows::valueIn(const Rows::Table& t, const Rows::Entry* row, std::string_view column)
{
    if (!row)
    {
        return nullptr;
    }

    const auto it = std::ranges::find(t.columns, column);

    if (it == t.columns.end())
    {
        return nullptr;
    }

    const auto i = std::size_t(it - t.columns.begin());
    return i < row->values.size() ? &row->values[i] : nullptr;
}

Rows::Table& Rows::local()
{
    return rows().local;
}

Rows::Table& Rows::global()
{
    return rows().global;
}

Rows::Table& Rows::current()
{
    return rows().collectGlobal ? rows().global : rows().local;
}

void Rows::collectGlobal(bool on)
{
    rows().collectGlobal = on;
}

Rows::Row Rows::newRow(std::string tag)
{
    Table& t = current();
    t.rows.push_back({ std::move(tag), {} });
    return Row(&t.rows.back().values);
}

void Rows::select(const Entry* globalRow, const Entry* localRow)
{
    rows().globalRow = globalRow;
    rows().localRow = localRow;
}

std::string Rows::currentTag()
{
    return rows().localRow ? rows().localRow->tag : std::string();
}

const std::any* Rows::find(std::string_view column)
{
    if (const std::any* v = valueIn(rows().local, rows().localRow, column))
    {
        return v;
    }

    return valueIn(rows().global, rows().globalRow, column);
}

} // namespace updraft::test
