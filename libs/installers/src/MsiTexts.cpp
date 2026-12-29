#include "MsiTexts.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <vector>

namespace updraft::installers
{

using base::Text;

std::string MsiTexts::add(const std::string& text)
{
    if (const auto known = m_holders.find(text); known != m_holders.end())
    {
        return known->second;
    }

    const std::string holder = "upd-text-" + std::to_string(m_holders.size() + 1);

    m_holders[text] = holder;
    m_texts[holder] = text;
    return holder;
}

std::string MsiTexts::holder(const std::string& text)
{
    return add(text);
}

std::string MsiTexts::named(const std::string& name)
{
    const std::string both = shortName(m_holders.size() + 1, name) + "|" + name;
    const std::string key = "|" + name; // one name for all files that are called so

    if (const auto known = m_holders.find(key); known != m_holders.end())
    {
        return known->second;
    }

    const std::string holder = add(key);

    m_texts[holder] = both;
    return holder;
}

// "F0000012.TXT": eight letters and three, as the format asks for, whether the disk uses them or not.
std::string MsiTexts::shortName(std::size_t number, const std::string& name)
{
    constexpr std::size_t kDigits = 7;
    std::string digits = std::to_string(number);
    const auto dot = name.rfind('.');
    std::string ending = dot == std::string::npos ? std::string() : Text::upperUnicode(name.substr(dot + 1));

    const auto isPlain = [](char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    };

    if (ending.size() > 3 || !std::ranges::all_of(ending, isPlain))
    {
        ending.clear();
    }

    digits.insert(0, kDigits - std::min(kDigits, digits.size()), '0');
    return "F" + digits + (ending.empty() ? "" : "." + ending);
}

std::string MsiTexts::fill(const std::string& table) const
{
    std::vector<std::string> rows = Text::split(table, '\n');

    for (std::string& row : rows)
    {
        const bool hasReturn = row.ends_with('\r');
        std::vector<std::string> fields = Text::split(hasReturn ? row.substr(0, row.size() - 1) : row, '\t');

        for (std::string& field : fields)
        {
            if (const auto text = m_texts.find(field); text != m_texts.end())
            {
                field = text->second;
            }
        }

        row = Text::join(fields, "\t") + (hasReturn ? "\r" : "");
    }

    return Text::join(rows, "\n");
}

} // namespace updraft::installers
