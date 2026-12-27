#include "updraft/model/MachineName.h"

#include "updraft/model/ApproverLabel.h"

namespace updraft
{

std::string MachineName::plain(std::string_view text)
{
    std::string line;

    for (const char c : text)
    {
        const bool space = static_cast<unsigned char>(c) <= ' ';
        if (!space)
        {
            line += c;
        }
        else if (!line.empty() && line.back() != ' ')
        {
            line += ' ';
        }
    }

    line = ApproverLabel::revealed(line);

    if (line.size() > kMost)
    {
        std::size_t end = kMost;

        while (end > 0 && (static_cast<unsigned char>(line[end]) & 0xC0) == 0x80)
        {
            --end; // not in the middle of a character
        }

        line.resize(end);
    }

    while (line.ends_with(' '))
    {
        line.pop_back();
    }

    return line;
}

std::string MachineName::reported(const base::Json& listed)
{
    for (const char* key : { "label", "hostname" })
    {
        if (std::string name = plain(listed[key].asString()); !name.empty())
        {
            return name;
        }
    }

    return {};
}

} // namespace updraft
