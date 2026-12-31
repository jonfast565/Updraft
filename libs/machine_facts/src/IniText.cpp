#include "updraft/machine_facts/IniText.h"

#include "updraft/base/Text.h"

#include <cstddef>

namespace updraft::agent
{

using base::Text;

std::string IniText::groupIn(const std::string& line)
{
    return line.size() > 2 && line.front() == '[' && line.back() == ']' ? line.substr(1, line.size() - 2)
                                                                        : std::string();
}

bool IniText::remark(const std::string& line)
{
    return line.empty() || line[0] == '#' || line[0] == ';';
}

IniText::Groups IniText::read(const std::string& text)
{
    Groups all;

    std::string group;
    for (const std::string& raw : Text::split(text, '\n'))
    {
        const std::string line = Text::trimmed(raw);
        const std::size_t eq = line.find('=');

        if (remark(line))
        {
            continue;
        }

        if (const std::string name = groupIn(line); !name.empty())
        {
            group = name;
        }
        else if (eq != std::string::npos)
        {
            all[group][Text::trimmed(line.substr(0, eq))] = Text::trimmed(line.substr(eq + 1));
        }
    }

    return all;
}

std::string IniText::with(const std::string& text, const std::string& group, const std::string& key,
                          const std::string& value)
{
    std::vector<std::string> out;
    std::string now;
    const std::string line = key + "=" + value;
    bool done = false;
    auto lines = Text::split(text, '\n');

    while (!lines.empty() && Text::trimmed(lines.back()).empty())
    {
        lines.pop_back();
    }

    for (const std::string& raw : lines)
    {
        const std::string one = Text::trimmed(raw);

        if (const std::string name = remark(one) ? "" : groupIn(one); !name.empty())
        {
            now = name;
        }

        const std::size_t eq = one.find('=');
        const bool same =
            now == group && !remark(one) && eq != std::string::npos && Text::trimmed(one.substr(0, eq)) == key;

        if (!same)
        {
            out.push_back(raw);
        }

        if (!done && now == group && (same || groupIn(one) == group))
        {
            out.push_back(line);
            done = true;
        }
    }

    if (!done)
    {
        out.push_back("[" + group + "]");
        out.push_back(line);
    }

    return Text::join(out, "\n") + "\n";
}

} // namespace updraft::agent
