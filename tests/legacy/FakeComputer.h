// +--------------------------------------------------------------------------------------------------+
// | File:        FakeComputer.h                                                                      |
// | Description: A pretend old computer in a folder, with a registry and shortcuts, whose power can  |
// |              go off mid-change.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeRegistry.h"
#include "updraft/base/Fs.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Registry.h"
#include "updraft/legacy/Shortcut.h"

#include <cstdio>
#include <filesystem>
#include <map>
#include <system_error>

using namespace updraft;

class FakeComputer : public legacy::Computer
{
public:
    explicit FakeComputer(std::string root)
        : root(std::move(root))
    {
        values.changing = [this]
        {
            change();
        };
    }

    std::string root;
    std::string version = "4.10.2222";
    FakeRegistry values;
    int changesLeft = -1; // the power goes off when it reaches 0

    void change();

    Kind kind(const std::string& p) const override;

    std::string inUse; // a folder that a program is in

    bool removeFolder(const std::string& p) override
    {
        change();

        if (!inUse.empty() && p == inUse)
        {
            return false;
        }

        std::error_code ec;

        return std::filesystem::is_empty(p, ec) && std::filesystem::remove(p, ec);
    }

    std::optional<std::vector<std::string>> list(const std::string& p) const override;

    std::map<std::string, std::string> places(bool) const override;

    std::string systemVersion() const override { return version; }

    bool administrator() const override { return true; }

    std::int64_t freeBytes(const std::string&) const override { return free; }

    std::int64_t free = 1'000'000'000;

    legacy::Registry* registry() override { return &values; }

    std::string packaged; // what belongs to the system's own package manager

    std::string keeper(const std::string& path) const override
    {
        return !packaged.empty() && path.starts_with(packaged) ? path + " belongs to a package" : std::string();
    }

    bool hasShortcuts = true;

    bool shortcuts() const override { return hasShortcuts; }

    std::string shortcutEnding(const std::string&) const override { return ".lnk"; }

    std::string makeShortcut(const legacy::Shortcut& s) override
    {
        change();
        return base::Fs::writeFileAtomic(s.path, s.target + "|" + s.arguments) ? "" : "no";
    }

    std::string unlisted; // a folder whose names the system doesn't tell

    std::string planted; // everything below it is reached over somebody else's link

    bool misled(const std::string& p, bool) const override
    {
        return !planted.empty() && p.rfind(planted + "/", 0) == 0;
    }

    std::string lacks(std::string_view command) const override
    {
        return command == "Symlink" ? "there are no links here" : "";
    }
};
