// +--------------------------------------------------------------------------------------------------+
// | File:        FakeValues.h                                                                        |
// | Description: A flat registry in memory in which every key exists.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Registry.h"
#include "updraft/legacy/RegValue.h"

#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::test
{

class FakeValues : public legacy::Registry
{
public:
    std::map<std::string, legacy::RegValue> all; // "HKLM\SOFTWARE\A|name"

    std::optional<legacy::RegValue> read(const std::string& k, const std::string& n) const override
    {
        const auto found = all.find(k + "|" + n);

        return found == all.end() ? std::nullopt : std::optional(found->second);
    }

    bool write(const std::string& k, const std::string& n, const legacy::RegValue& v) override
    {
        all[k + "|" + n] = v;
        return true;
    }

    bool remove(const std::string& k, const std::string& n) override { return all.erase(k + "|" + n) == 1; }

    bool exists(const std::string&) const override { return true; }

    bool create(const std::string&) override { return true; }

    bool removeKey(const std::string&) override { return true; }

    std::vector<std::string> names(const std::string&) const override { return {}; }

    std::vector<std::string> keys(const std::string&) const override { return {}; }
};

} // namespace updraft::test
