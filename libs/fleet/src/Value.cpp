#include "Value.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <charconv>

namespace updraft::fleet
{

std::optional<double> Value::number(const base::Json& v)
{
    if (v.isNumber())
    {
        return v.asNumber();
    }

    if (v.isBool())
    {
        return v.asBool() ? 1.0 : 0.0;
    }

    if (v.isString())
    {
        return parse(v.asString());
    }

    return std::nullopt;
}

int Value::compare(const base::Json& a, const base::Json& b)
{
    const auto da = number(a);
    const auto db = number(b);
    if (da && db)
    {
        return *da < *db ? -1 : (*da > *db ? 1 : 0);
    }

    return text(a).compare(text(b));
}

std::optional<double> Value::parse(std::string_view s)
{
    const std::string trimmed = base::Text::trimmedUnicode(s);
    std::string_view body = trimmed;

    if (!body.empty() && body.front() == '+')
    {
        body.remove_prefix(1);
    }

    double d = 0;

    const auto [end, ec] = std::from_chars(body.data(), body.data() + body.size(), d);
    if (body.empty() || ec != std::errc() || end != body.data() + body.size())
    {
        return std::nullopt;
    }

    return d;
}

} // namespace updraft::fleet
