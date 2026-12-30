// +--------------------------------------------------------------------------------------------------+
// | File:        RiscComputer.h                                                                      |
// | Description: What an Updraft package changes on RISC OS: files with their types.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RiscFile.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/PackManFiles.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::riscos
{

// What an Updraft package changes on RISC OS: files with their types. Nobody signs in there, so everybody is an
// administrator, and what PackMan installed is left to PackMan.
class RiscComputer : public legacy::Computer
{
public:
    Kind kind(const std::string& path) const override { return RiscFile::kind(path); }

    bool removeFolder(const std::string& path) override;
    std::optional<std::vector<std::string>> list(const std::string& folder) const override;

    std::int64_t freeBytes(const std::string& path) const override { return RiscFile::room(path).free; }

    std::map<std::string, std::string> places(bool everyone) const override;
    std::string systemVersion() const override;

    bool administrator() const override { return true; }

    std::optional<std::string> variable(const std::string& name) const override;
    void wait(int ms) override;

    bool shortcuts() const override { return false; } // it has none

    std::string makeShortcut(const legacy::Shortcut&) override { return "RISC OS has no shortcuts"; }

    std::string nameFor(const std::string& file, const std::string& name) const override;
    std::optional<bool> copy(const std::string& from, const std::string& to, bool fromPackage) override;
    std::string keeper(const std::string& path) const override;
    std::string lacks(std::string_view command) const override;

    static const std::string& home(); // the disc that RISC OS started from: "SDFS::RISCOSpi.$"

private:
    static std::optional<std::string> packManFile(const std::string& name);

    mutable std::map<std::string, int> m_types; // of files from a package, by where they were unpacked
    mutable std::optional<legacy::PackManFiles> m_packMan;
    mutable std::uint32_t m_asked = 0; // when PackMan's records were read
};

} // namespace updraft::riscos
