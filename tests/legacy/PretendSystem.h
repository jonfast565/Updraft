#pragma once
// An old system whose own settings can be kept: real files, and services and registry values that are only written down.
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/SystemAccess.h"

#include <cstdio>
#include <filesystem>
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
        const auto i = all.find(k + "|" + n);
        return i == all.end() ? std::nullopt : std::optional(i->second);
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
    bool nt = false, knowsRights = true;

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

class Ground : public legacy::Computer
{
public:
    Kind kind(const std::string& p) const override
    {
        std::error_code ec;
        const auto s = std::filesystem::symlink_status(p, ec);
        return std::filesystem::is_symlink(s)     ? Kind::Link
               : std::filesystem::is_directory(s) ? Kind::Folder
               : std::filesystem::exists(s)       ? Kind::File
                                                  : Kind::None;
    }

    bool removeFolder(const std::string&) override { return false; }

    std::optional<std::vector<std::string>> list(const std::string&) const override { return std::nullopt; }

    std::map<std::string, std::string> places(bool) const override { return {}; }

    std::string systemVersion() const override { return "10.4"; }

    bool administrator() const override { return admin; }

    std::string makeShortcut(const legacy::Shortcut&) override { return "no"; }

    bool admin = true;
};

} // namespace updraft::test
