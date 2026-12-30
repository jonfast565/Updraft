// +--------------------------------------------------------------------------------------------------+
// | File:        RiscOsPaths.h                                                                       |
// | Description: Paths of RISC OS: SDFS::Disc.$.Folder.a/txt.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/PathBuilder.h"

namespace updraft::base
{

// Paths of RISC OS: SDFS::Disc.$.Folder.a/txt. The dot separates folders there, so the one before an extension is
// written as a slash, and a space as a hard space (0xA0 in its character set).
class RiscOsPaths : public PathBuilder
{
public:
    PathStyle style() const override { return PathStyle::RiscOs; }

    std::string_view name() const override { return "riscos"; }

    char separator() const override { return '.'; }

    std::string folderOf(std::string_view path) const override;
    bool absolute(std::string_view path) const override;
    std::string problemOf(std::string_view name) const override;
    std::string fromScript(std::string_view path) const override;
    std::string toScript(std::string_view path) const override;

    std::string nameOf(std::string_view path) const override;

    bool isTop(std::string_view part) const override { return !part.empty() && topLength(part) == part.size(); }

    std::string_view topNeeded() const override { return "a disc, such as file:///SDFS::RISCOSpi.$/Updates"; }

protected:
    std::string ownName(std::string_view name) const override;

private:
    static constexpr char kHardSpace = '\xA0';

    // "SDFS::RISCOSpi.$" at the start of a path: how long it is, 0 when there is none.
    static std::size_t topLength(std::string_view path);
    // One part of a path: nothing the system reads as something else, such as ^ (up), @ (here) or <a variable>.
    static bool usable(std::string_view part, std::string_view butAlso = {});
    static std::string swapped(std::string_view text); // "a.txt" to "a/txt" and back
};

} // namespace updraft::base
