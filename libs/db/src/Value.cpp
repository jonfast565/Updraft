#include "updraft/db/Value.h"

#include <cstdlib>

namespace updraft::db
{

namespace
{

struct ToText
{
    std::string operator()(std::monostate) const { return {}; }

    std::string operator()(std::int64_t v) const { return std::to_string(v); }

    std::string operator()(double v) const { return std::to_string(v); }

    std::string operator()(const std::string& v) const { return v; }

    std::string operator()(const Blob& v) const { return std::string(v.begin(), v.end()); }
};

} // namespace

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

    const Value& v = m_values[i];

    if (const auto* n = std::get_if<std::int64_t>(&v))
    {
        return *n;
    }

    if (const auto* d = std::get_if<double>(&v))
    {
        return static_cast<std::int64_t>(*d);
    }

    return std::strtoll(text(i).c_str(), nullptr, 10);
}

double Row::real(std::size_t i, double def) const
{
    if (isNull(i))
    {
        return def;
    }

    const Value& v = m_values[i];

    if (const auto* d = std::get_if<double>(&v))
    {
        return *d;
    }

    if (const auto* n = std::get_if<std::int64_t>(&v))
    {
        return static_cast<double>(*n);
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

    if (const auto* b = std::get_if<Blob>(&m_values[i]))
    {
        return *b;
    }

    const std::string s = text(i);
    return Blob(s.begin(), s.end());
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
