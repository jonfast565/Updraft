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
    const auto found = m_sections.find(section);

    if (found == m_sections.end())
    {
        return {};
    }

    const auto otherFound = found->second.find(key);

    return otherFound == found->second.end() ? std::string() : otherFound->second;
}

View::Badge IniReader::badge(const std::string& section, const char* key) const
{
    const std::string currentText = text(section, key);

    if (currentText.empty() || currentText[0] < '0' || currentText[0] > '4')
    {
        return {};
    }

    return { View::Tone(currentText[0] - '0'), currentText.substr(1) };
}

} // namespace updraft::legacy
