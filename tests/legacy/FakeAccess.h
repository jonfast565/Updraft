// +--------------------------------------------------------------------------------------------------+
// | File:        FakeAccess.h                                                                        |
// | Description: The system settings of a pretend old computer: services, file rights and registry,  |
// |              noting what was changed.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeValues.h"
#include "updraft/legacy/Registry.h"
#include "updraft/legacy/SystemAccess.h"

#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// An old system whose own settings can be kept: real files, and services and registry values that are only written
// down.

namespace updraft::test
{

class FakeAccess : public legacy::SystemAccess
{
public:
    std::string name = "macos";
    mutable FakeValues values;
    mutable std::map<std::string, Service> all;
    mutable std::map<std::string, std::string> owners; // the rights of files
    std::string shared;                                // a folder that others can change
    mutable std::vector<std::string> did;
    std::string broken; // it does not come up
    bool nt = false;
    bool knowsRights = true;

    std::string system() const override { return name; }

    bool guarded(const std::string& p) const override { return shared.empty() || p.rfind(shared, 0) != 0; }

    std::string rights(const std::string& p) const override { return owners.count(p) ? owners[p] : "all"; }

    bool setRights(const std::string& p, const std::string& r) const override
    {
        owners[p] = r;
        return true;
    }

    bool fits(Readers who, const std::string& r) const override
    {
        return who == Readers::AsItIs || (who == Readers::Admins) == (r == "admins");
    }

    std::string rightsFor(Readers who, const std::string& r) const override
    {
        return who == Readers::Admins ? "admins" : who == Readers::Everyone || r.empty() ? "all" : r;
    }

    bool restricts(const std::string&) const override { return knowsRights; }

    bool put(const std::string& from, const std::string& to) const override
    {
        owners[to] = owners[from];

        std::error_code ec;

        std::filesystem::rename(from, to, ec);
        return !ec;
    }

    legacy::Registry* registry() const override { return nt ? &values : nullptr; }

    bool services() const override { return nt; }

    Service service(const std::string& n) const override { return all[n]; }

    std::string setStart(const std::string& n, int start) const override
    {
        did.push_back(n + " starts " + std::to_string(start));
        all[n].start = start;
        return {};
    }

    std::string run(const std::string& n, bool up) const override
    {
        did.push_back(n + (up ? " up" : " down"));

        if (up && n == broken)
        {
            return "timeout";
        }

        if (up && all[n].start == Service::kDisabled)
        {
            return "failed";
        }

        all[n].up = up;
        return {};
    }
};

} // namespace updraft::test
