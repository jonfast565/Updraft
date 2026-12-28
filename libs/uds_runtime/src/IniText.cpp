#include "updraft/uds/IniText.h"

#include "updraft/base/Text.h"

#include <cstddef>
#include <cstdio>

namespace updraft::uds
{

using base::Text;

IniText IniText::parse(std::string_view text)
{
    IniText ini;

    if (text.find("\r\n") != std::string_view::npos)
    {
        ini.m_eol = "\r\n";
    }

    std::string otherText;

    for (const char c : text)
    {
        if (c != '\r')
        {
            otherText += c;
        }
    }

    ini.m_lines = Text::split(otherText, '\n');

    if (!ini.m_lines.empty() && ini.m_lines.back().empty())
    {
        ini.m_lines.pop_back();
    }

    return ini;
}

std::string IniText::serialize() const
{
    return m_lines.empty() ? std::string() : Text::join(m_lines, m_eol) + m_eol;
}

bool IniText::sameName(const std::string& a, const std::string& b)
{
    return a == b || Text::lowerUnicode(a) == Text::lowerUnicode(b);
}

bool IniText::header(const std::string& line, std::string* name)
{
    const std::string trimmed = Text::trimmedUnicode(line);

    if (trimmed.size() < 2 || trimmed.front() != '[' || trimmed.back() != ']')
    {
        return false;
    }

    *name = Text::trimmedUnicode(std::string_view(trimmed).substr(1, trimmed.size() - 2));

    return true;
}

std::pair<int, int> IniText::section(const std::string& sec) const
{
    const int n = int(m_lines.size());
    for (int i = 0; i < n; ++i)
    {
        std::string name;

        if (!header(m_lines[std::size_t(i)], &name) || !sameName(name, sec))
        {
            continue;
        }

        int j = i + 1;

        while (j < n && !header(m_lines[std::size_t(j)], &name))
        {
            ++j;
        }

        return { i + 1, j };
    }

    return { -1, -1 };
}

int IniText::findKey(int b, int e, const std::string& key) const
{
    for (int i = b; i < e; ++i)
    {
        const std::string trimmed = Text::trimmedUnicode(m_lines[std::size_t(i)]);

        if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#')
        {
            continue;
        }

        const std::size_t eq = trimmed.find('=');
        if (eq != std::string::npos && eq > 0 &&
            sameName(Text::trimmedUnicode(std::string_view(trimmed).substr(0, eq)), key))
        {
            return i;
        }
    }

    return -1;
}

void IniText::set(const std::string& sec, const std::string& key, const std::string& val)
{
    const auto [b, e] = section(sec);
    const std::string line = key + "=" + val;

    if (b < 0)
    {
        if (!m_lines.empty() && !Text::trimmedUnicode(m_lines.back()).empty())
        {
            m_lines.emplace_back();
        }

        m_lines.push_back("[" + sec + "]");
        m_lines.push_back(line);
        return;
    }

    const int k = findKey(b, e, key);
    if (k >= 0)
    {
        m_lines[std::size_t(k)] = line;
        return;
    }

    int at = e;

    while (at > b && Text::trimmedUnicode(m_lines[std::size_t(at - 1)]).empty())
    {
        --at;
    }

    m_lines.insert(m_lines.begin() + at, line);
}

bool IniText::remove(const std::string& sec, const std::string& key)
{
    const auto [b, e] = section(sec);

    if (b < 0)
    {
        return false;
    }

    const int k = findKey(b, e, key);

    if (k < 0)
    {
        return false;
    }

    m_lines.erase(m_lines.begin() + k);
    return true;
}

std::optional<std::string> IniText::get(const std::string& sec, const std::string& key) const
{
    const auto [b, e] = section(sec);

    if (b < 0)
    {
        return std::nullopt;
    }

    const int k = findKey(b, e, key);

    if (k < 0)
    {
        return std::nullopt;
    }

    const std::string trimmed = Text::trimmedUnicode(m_lines[std::size_t(k)]);

    return Text::trimmedUnicode(std::string_view(trimmed).substr(trimmed.find('=') + 1));
}

} // namespace updraft::uds
