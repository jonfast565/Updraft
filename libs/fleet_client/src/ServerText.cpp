#include "updraft/fleet_client/ServerText.h"

#include "updraft/base/Text.h"

namespace updraft::fleet_client
{

using base::Json;

namespace
{

bool hidden(char16_t c)
{
    return c < 0x20 || (c >= 0x7f && c < 0xa0) || c == 0x061c || c == 0x200e || c == 0x200f ||
           (c >= 0x2028 && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069);
}

std::string without(std::string_view s, bool lines)
{
    std::u16string out;

    for (const char16_t c : base::Text::toUtf16(s))
    {
        if (!hidden(c) || (lines && (c == u'\n' || c == u'\t' || c == u'\r')))
        {
            out += c;
        }
    }

    return base::Text::fromUtf16(out);
}

} // namespace

std::string ServerText::line(std::string_view s)
{
    return without(s, false);
}

std::string ServerText::output(std::string_view s)
{
    return without(s, true);
}

Json ServerText::clean(const Json& j)
{
    if (j.isString())
    {
        return line(j.asString());
    }

    if (j.isArray())
    {
        Json out = Json::Array{};

        for (const Json& e : j.array())
        {
            out.push(clean(e));
        }

        return out;
    }

    if (!j.isObject())
    {
        return j;
    }

    Json out = Json::Object();

    for (const auto& [k, v] : j.object())
    {
        out.set(line(k), k == "data" && v.isString() ? Json(output(v.asString())) : clean(v));
    }

    return out;
}

} // namespace updraft::fleet_client
