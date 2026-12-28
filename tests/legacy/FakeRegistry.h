// +--------------------------------------------------------------------------------------------------+
// | File:        FakeRegistry.h                                                                      |
// | Description: A registry in memory with a tree of keys, which reports each change before making   |
// |              it.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Registry.h"
#include "updraft/legacy/RegValue.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>

using namespace updraft;

class FakeRegistry : public legacy::Registry
{
public:
    using Values = std::map<std::string, legacy::RegValue>;
    std::map<std::string, Values> all;
    std::function<void()> changing;

    std::optional<legacy::RegValue> read(const std::string& k, const std::string& n) const override
    {
        const auto found = all.find(k);

        return found == all.end() || !found->second.count(n) ? std::nullopt
                                                             : std::optional<legacy::RegValue>(found->second.at(n));
    }

    bool write(const std::string& k, const std::string& n, const legacy::RegValue& v) override
    {
        create(k);
        changing();
        all[k][n] = v;
        return true;
    }

    bool remove(const std::string& k, const std::string& n) override
    {
        changing();
        return all[k].erase(n) == 1;
    }

    bool exists(const std::string& k) const override { return k.find('\\') == std::string::npos || all.count(k); }

    bool create(const std::string& k) override
    {
        for (std::size_t at = k.find('\\'); at != std::string::npos; at = k.find('\\', at + 1))
        {
            all[k.substr(0, k.find('\\', at + 1))];
        }

        return true;
    }

    bool removeKey(const std::string& k) override
    {
        changing();
        return names(k).empty() && keys(k).empty() && all.erase(k) == 1;
    }

    std::vector<std::string> names(const std::string& k) const override;

    std::vector<std::string> keys(const std::string& k) const override;
};
