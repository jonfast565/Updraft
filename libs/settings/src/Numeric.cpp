#include "Numeric.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <cstddef>

namespace updraft::settings
{

bool Numeric::four(const std::string& t, bool* any)
{
    const auto parts = base::Text::split(t, '.');
    *any = t == "0.0.0.0";

    const auto matches = [](const std::string& p)
    {
        return !p.empty() && p.size() <= 3 && std::all_of(p.begin(), p.end(), digit) &&
               (p.size() == 1 || p[0] != '0') && std::stoi(p) <= 255;
    };

    return parts.size() == 4 && std::all_of(parts.begin(), parts.end(), matches);
}

bool Numeric::six(const std::string& t, bool* any)
{
    const std::size_t gap = t.find("::");

    if (gap != std::string::npos && t.find("::", gap + 1) != std::string::npos)
    {
        return false;
    }

    std::vector<int> head;
    std::vector<int> tail;
    bool good = groups(gap == std::string::npos ? t : t.substr(0, gap), &head);

    if (gap != std::string::npos)
    {
        good = good && groups(t.substr(gap + 2), &tail);
    }

    const std::size_t count = head.size() + tail.size();
    if (!good || (gap == std::string::npos ? count != 8 : count > 7))
    {
        return false;
    }

    head.resize(8 - tail.size());
    head.insert(head.end(), tail.begin(), tail.end());

    const auto matches = [](int g)
    {
        return g == 0;
    };

    const bool nothing = std::all_of(head.begin(), head.begin() + 5, matches) && head[6] == 0 && head[7] == 0;
    *any = nothing && (head[5] == 0 || head[5] == 0xffff);

    return true;
}

bool Numeric::groups(const std::string& t, std::vector<int>* out)
{
    if (t.empty())
    {
        return true;
    }

    const auto parts = base::Text::split(t, ':');
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const std::string& part = parts[i];

        bool ignored = false;
        if (i + 1 == parts.size() && four(part, &ignored))
        {
            const auto otherParts = base::Text::split(part, '.');

            out->push_back(std::stoi(otherParts[0]) * 256 + std::stoi(otherParts[1]));
            out->push_back(std::stoi(otherParts[2]) * 256 + std::stoi(otherParts[3]));
            continue;
        }

        const auto matches = [](char c)
        {
            return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        };

        const bool hex = !part.empty() && part.size() <= 4 && std::all_of(part.begin(), part.end(), matches);
        if (!hex)
        {
            return false;
        }

        out->push_back(std::stoi(part, nullptr, 16));
    }

    return true;
}

} // namespace updraft::settings
