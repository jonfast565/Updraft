// +--------------------------------------------------------------------------------------------------+
// | File:        MacOSXComputer.h                                                                    |
// | Description: What an Updraft package changes on Mac OS X: files with their permissions, links    |
// |              and shortcuts.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Shortcut.h"

namespace updraft::macosx
{

// What an Updraft package changes on Mac OS X: files with their permissions, links and shortcuts.
class MacOSXComputer : public legacy::Computer
{
public:
    Kind kind(const std::string& path) const override;
    bool removeFolder(const std::string& path) override;
    std::optional<std::vector<std::string>> list(const std::string& folder) const override;
    std::int64_t freeBytes(const std::string& path) const override;
    std::map<std::string, std::string> places(bool everyone) const override;
    std::string systemVersion() const override;
    bool administrator() const override;
    std::optional<std::string> variable(const std::string& name) const override;
    void wait(int ms) override;
    std::string find(const std::string& program) const override;
    int mode(const std::string& path) const override;
    bool setMode(const std::string& path, int mode) override;
    std::string linkTarget(const std::string& path) const override;
    bool makeLink(const std::string& target, const std::string& path) override;
    bool misled(const std::string& path, bool followed) const override;
    // An application is linked to; anything else is a small script that Terminal opens.
    std::string makeShortcut(const legacy::Shortcut& shortcut) override;
    std::string shortcutEnding(const std::string& target) const override;
};

} // namespace updraft::macosx
