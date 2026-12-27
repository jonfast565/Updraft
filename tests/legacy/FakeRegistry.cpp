#include "FakeRegistry.h"

#include <cstring>

using namespace updraft;

std::vector<std::string> FakeRegistry::names(const std::string& k) const
{
    std::vector<std::string> out;

    if (const auto found = all.find(k); found != all.end())
    {
        for (const auto& [n, v] : found->second)
        {
            out.push_back(n);
        }
    }

    return out;
}

std::vector<std::string> FakeRegistry::keys(const std::string& k) const
{
    std::vector<std::string> out;

    for (const auto& [name, v] : all)
    {
        if (name.rfind(k + "\\", 0) == 0 && name.find('\\', k.size() + 1) == std::string::npos)
        {
            out.push_back(name.substr(k.size() + 1));
        }
    }

    return out;
}
