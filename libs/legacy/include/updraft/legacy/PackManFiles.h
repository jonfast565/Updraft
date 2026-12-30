// +--------------------------------------------------------------------------------------------------+
// | File:        PackManFiles.h                                                                      |
// | Description: Which files belong to the packages of RISC OS' package manager, PackMan, so that    |
// |              Updraft leaves them alone.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// Which files belong to the packages of RISC OS' package manager, PackMan, so that Updraft leaves them alone. PackMan's
// folder has a line for each package in `Status`, where its folders really are in `Paths`, and the files of each in
// `Info.<package>.Files`. What can't be read or isn't understood counts as "belongs to one".
class UPDRAFT_LEGACY_EXPORT PackManFiles
{
public:
    // How this system reads them. Tests have their own.
    struct Reader
    {
        std::function<std::optional<std::string>(const std::string&)> read; // of PackMan's folder: "Info.SciCalc.Files"
        std::function<std::string(const std::string&)> real; // a path without variables or "^", "" = it can't say
    };

    // False when something can't be read; then why() says what, and everything counts as a package's.
    bool load(const Reader& reader);
    // Why this file, or a folder for what is in it, has to be left alone, "" = it hasn't. `path`: as Reader::real gives
    // it.
    std::string refusal(const std::string& path) const;

    // Each path that PackMan knows by a name of its own: "Apps" is "<Boot$Dir>.^.Apps".
    using Places = std::map<std::string, std::string>;
    static std::optional<Places> readPaths(std::string_view text);
    // The packages that have files here.
    static std::optional<std::vector<std::string>> readStatus(std::string_view text);
    static std::optional<std::vector<std::string>> readFiles(std::string_view text); // without the folders
    // Where a file from such a list is, by the longest name that fits; "" = no name does.
    static std::string place(const Places& places, const std::string& file, const std::string& package);

private:
    static std::vector<std::string> lines(std::string_view text);
    static bool plain(std::string_view line);
    bool fail(const std::string& what);
    bool add(const Reader& reader, const Places& places, const std::string& package);

    std::map<std::string, std::string> m_owners; // by path, in small letters
    std::string m_why = "PackMan's records were not read";
};

} // namespace updraft::legacy
