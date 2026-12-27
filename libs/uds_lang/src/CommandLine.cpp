#include "CommandLine.h"

#include "updraft/base/Text.h"

namespace updraft::uds
{

void CommandLine::value(const std::string& v)
{
    if (v.empty())
    {
        m_empty = m_empty || m_out.empty() || isSpace(m_out.back());
        return;
    }

    m_empty = false;

    // two quotes just before say nothing, but with one more they would be a quotation mark
    if (m_quotes == 2)
    {
        m_out.resize(m_out.size() - 2);
        m_quotes = 0;
    }

    const bool inside = m_inside != (m_quotes == 1);
    const bool plain = v.find('"') == std::string::npos && !hasSpace(v);

    if (!inside && !plain)
    {
        add('"');
    }

    for (const char c : v)
    {
        if (c == '"')
        {
            add(c);
            add(c);
        }

        add(c);
    }

    if (!inside && !plain)
    {
        add('"');
    }
}

bool CommandLine::hasSpace(const std::string& v)
{
    for (const char16_t c : base::Text::toUtf16(v))
    {
        if ((c < 0xD800 || c > 0xDFFF) && base::Text::isUnicodeSpace(c))
        {
            return true;
        }
    }

    return false;
}

void CommandLine::add(char c)
{
    // a word of nothing but empty values is an empty word, or the next one would take its place
    if (m_empty && !m_inside && isSpace(c))
    {
        m_out += "\"\"";
    }

    m_empty = false;
    m_out += c;

    if (c == '"')
    {
        m_quotes = m_quotes == 2 ? 0 : m_quotes + 1;
        return;
    }

    if (m_quotes == 1)
    {
        m_inside = !m_inside;
    }

    m_quotes = 0;
}

} // namespace updraft::uds
