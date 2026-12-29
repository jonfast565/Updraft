#include "updraft/help/HelpLinks.h"

#include <algorithm>

namespace updraft::help
{

std::vector<HelpLinks::Link> HelpLinks::of(std::string_view markdown)
{
    std::vector<Link> out;

    for (std::size_t at = markdown.find("]("); at != std::string_view::npos; at = markdown.find("](", at + 2))
    {
        const std::size_t end = markdown.find(')', at);

        if (end == std::string_view::npos)
        {
            break;
        }

        const std::size_t open = markdown.rfind('[', at);
        const bool picture = open != std::string_view::npos && open > 0 && markdown[open - 1] == '!';

        out.push_back({ std::string(markdown.substr(at + 2, end - at - 2)), picture });
    }

    return out;
}

bool HelpLinks::validName(std::string_view name)
{
    const auto allowed = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    };

    return !name.empty() && name.size() <= 60 && std::ranges::all_of(name, allowed);
}

std::string HelpLinks::topic(std::string_view target)
{
    constexpr std::string_view scheme = "help:";

    if (!target.starts_with(scheme) || !validName(target.substr(scheme.size())))
    {
        return {};
    }

    return std::string(target.substr(scheme.size()));
}

std::string HelpLinks::picture(std::string_view target)
{
    constexpr std::string_view folder = "pictures/";
    constexpr std::string_view kind = ".png";

    if (!target.starts_with(folder) || !target.ends_with(kind) || target.size() < folder.size() + kind.size())
    {
        return {};
    }

    const std::string_view file = target.substr(folder.size());

    return validName(file.substr(0, file.size() - kind.size())) ? std::string(file) : std::string();
}

bool HelpLinks::web(std::string_view target)
{
    return target.starts_with("https://");
}

} // namespace updraft::help
