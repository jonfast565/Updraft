// +--------------------------------------------------------------------------------------------------+
// | File:        Mac9Computer.h                                                                      |
// | Description: What an Updraft package changes on Mac OS 9: files with both their forks, and       |
// |              aliases as shortcuts.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacFile.h"
#include "MacSystem.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Shortcut.h"

namespace updraft::macos9
{

// What an Updraft package changes on Mac OS 9: files with both their forks, and aliases as shortcuts.
class Mac9Computer : public legacy::Computer
{
public:
    Kind kind(const std::string& path) const override;
    bool removeFolder(const std::string& path) override;
    std::optional<std::vector<std::string>> list(const std::string& folder) const override;
    std::int64_t freeBytes(const std::string& path) const override;
    std::map<std::string, std::string> places(bool everyone) const override;
    std::string systemVersion() const override;

    bool administrator() const override { return true; } // everybody is

    void wait(int ms) override;

    bool shortcuts() const override { return !MacSystem::before7(); } // System 6 has no aliases

    std::string makeShortcut(const legacy::Shortcut& shortcut) override;
    std::string nameFor(const std::string& file, const std::string& name) const override;
    std::optional<bool> copy(const std::string& from, const std::string& to, bool fromPackage) override;
    std::string lacks(std::string_view command) const override;

private:
    static bool about(const std::string& path, CInfoPBRec* out, FSSpec* spec);
    static bool copyFork(const FSSpec& from, const FSSpec& to, MacFile::Fork fork);
    static bool wrapped(const std::string& file); // as MacBinary
    static std::string aliasTo(const FSSpec& target, FSSpec* alias, const CInfoPBRec& about);
};

} // namespace updraft::macos9
