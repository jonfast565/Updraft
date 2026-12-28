#include "updraft/db/Row.h"

#include "ToText.h"

#include <cstdlib>

namespace updraft::db
{

bool Row::isNull(std::size_t i) const
{
    return i >= m_values.size() || std::holds_alternative<std::monostate>(m_values[i]);
}

std::int64_t Row::integer(std::size_t i, std::int64_t def) const
{
    if (isNull(i))
    {
        return def;
    }

    const Value& value = m_values[i];

    if (const auto* number = std::get_if<std::int64_t>(&value))
    {
        return *number;
    }

    if (const auto* number = std::get_if<double>(&value))
    {
        return static_cast<std::int64_t>(*number);
    }

    return std::strtoll(text(i).c_str(), nullptr, 10);
}

double Row::real(std::size_t i, double def) const
{
    if (isNull(i))
    {
        return def;
    }

    const Value& value = m_values[i];

    if (const auto* number = std::get_if<double>(&value))
    {
        return *number;
    }

    if (const auto* number = std::get_if<std::int64_t>(&value))
    {
        return static_cast<double>(*number);
    }

    return std::strtod(text(i).c_str(), nullptr);
}

std::string Row::text(std::size_t i) const
{
    return isNull(i) ? std::string() : std::visit(ToText{}, m_values[i]);
}

Blob Row::blob(std::size_t i) const
{
    if (isNull(i))
    {
        return {};
    }

    if (const auto* blob = std::get_if<Blob>(&m_values[i]))
    {
        return *blob;
    }

    const std::string currentText = text(i);

    return Blob(currentText.begin(), currentText.end());
}

int Row::indexOf(const std::string& name) const
{
    for (std::size_t i = 0; i < m_columns->size(); ++i)
    {
        if ((*m_columns)[i] == name)
        {
            return static_cast<int>(i);
        }
    }

    return -1;
}

} // namespace updraft::db
