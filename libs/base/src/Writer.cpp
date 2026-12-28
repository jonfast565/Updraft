#include "Writer.h"

#include "Decimal.h"
#include "updraft/base/Json.h"

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace updraft::base
{

void Writer::write(const Json& v, int level)
{
    switch (v.type())
    {
    case Json::Type::Null:
        m_out += "null";
        break;
    case Json::Type::Bool:
        m_out += v.asBool() ? "true" : "false";
        break;
    case Json::Type::Number:
        number(v.asNumber());
        break;
    case Json::Type::String:
        string(v.asString());
        break;
    case Json::Type::Array:
        array(v.array(), level);
        break;
    case Json::Type::Object:
        object(v.object(), level);
        break;
    }
}

void Writer::newline(int level)
{
    if (m_indent < 0)
    {
        return;
    }

    m_out += '\n';
    m_out.append(static_cast<std::size_t>(level * m_indent), ' ');
}

void Writer::number(double d)
{
    if (!std::isfinite(d))
    {
        m_out += "null";
        return;
    }

    char buf[40];
    const bool whole = d == std::floor(d) && std::fabs(d) < 1e15;

    m_out.append(buf, whole ? std::to_chars(buf, buf + sizeof buf, static_cast<std::int64_t>(d)).ptr
                            : Decimal::write(d, buf, buf + sizeof buf));
}

const char* Writer::shortEscape(unsigned char c)
{
    switch (c)
    {
    case '"':
        return "\\\"";
    case '\\':
        return "\\\\";
    case '\n':
        return "\\n";
    case '\r':
        return "\\r";
    case '\t':
        return "\\t";
    case '\b':
        return "\\b";
    case '\f':
        return "\\f";
    default:
        return nullptr;
    }
}

void Writer::string(const std::string& s)
{
    m_out += '"';

    for (const unsigned char c : s)
    {
        if (const char* escape = shortEscape(c))
        {
            m_out += escape;
            continue;
        }

        if (c >= 0x20)
        {
            m_out += char(c);
            continue;
        }

        char escaped[8];

        std::snprintf(escaped, sizeof escaped, "\\u%04x", c);
        m_out += escaped;
    }

    m_out += '"';
}

void Writer::array(const Json::Array& a, int level)
{
    if (a.empty())
    {
        m_out += '[';

        if (m_openEmpty)
        {
            newline(level);
        }

        m_out += ']';
        return;
    }

    m_out += '[';

    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if (i)
        {
            m_out += ',';
        }

        newline(level + 1);
        write(a[i], level + 1);
    }

    newline(level);
    m_out += ']';
}

void Writer::object(const Json::Object& o, int level)
{
    if (o.empty())
    {
        m_out += '{';

        if (m_openEmpty)
        {
            newline(level);
        }

        m_out += '}';
        return;
    }

    m_out += '{';

    bool first = true;
    for (const auto& [key, val] : o)
    {
        if (!first)
        {
            m_out += ',';
        }

        first = false;
        newline(level + 1);
        string(key);
        m_out += m_indent < 0 ? ":" : ": ";
        write(val, level + 1);
    }

    newline(level);
    m_out += '}';
}

} // namespace updraft::base
