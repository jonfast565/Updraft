#include "IniReader.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/View.h"

#include <map>

namespace updraft::legacy
{

IniReader::IniReader(std::string_view text)
{
    std::map<std::string, std::string>* section = nullptr;
    for (std::string line : base::Text::split(text, '\n'))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }

        const std::size_t equals = line.find('=');
        if (line.size() > 2 && line[0] == '[' && line.back() == ']')
        {
            section = &m_sections[line.substr(1, line.size() - 2)];
        }
        else if (section && equals != std::string::npos)
        {
            (*section)[line.substr(0, equals)] = line.substr(equals + 1);
        }
    }
}

std::string IniReader::text(const std::string& section, const char* key) const
{
    const auto s = m_sections.find(section);

    if (s == m_sections.end())
    {
        return {};
    }

    const auto v = s->second.find(key);
    return v == s->second.end() ? std::string() : v->second;
}

View::Badge IniReader::badge(const std::string& section, const char* key) const
{
    const std::string v = text(section, key);

    if (v.empty() || v[0] < '0' || v[0] > '4')
    {
        return {};
    }

    return { View::Tone(v[0] - '0'), v.substr(1) };
}

} // namespace updraft::legacy
