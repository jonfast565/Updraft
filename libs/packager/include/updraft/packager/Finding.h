// +--------------------------------------------------------------------------------------------------+
// | File:        Finding.h                                                                           |
// | Description: What a file turned out to be, and what it says about itself.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/mac_apps/CodeSign.h"
#include "updraft/model/InstallerSpec.h"
#include "updraft/packager/Export.h"
#include "updraft/packager/Program.h"
#include "updraft/pictures/Picture.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::base
{

class ScratchDir;

}

namespace updraft::packager
{

// What a file turned out to be, and what it says about itself.
struct UPDRAFT_PACKAGER_EXPORT Finding
{
    enum class Kind
    {
        Installer,  // a vendor's own: .msi, .pkg, a setup program
        DiskImage,  // with one Mac application on it
        OldArchive, // StuffIt, for old Macs
        MacApp,     // an application on its own
        Program,
        Script,
        LinuxPackage,   // .deb, .rpm
        UpdraftPackage, // finished already
        Folder,         // files that belong together, also those of an archive
        File,           // anything else
    };

    Kind kind = Kind::File;
    std::string what; // in a few words: "MSI installer"
    std::string path; // what gets packaged: the file itself, or what was found in it
    std::string name;
    std::string version;
    std::string company;
    bool guessed = false;                    // the version is only what the file is called
    std::optional<InstallerSpec::Type> type; // of an installer; Custom when it is not a kind this knows
    std::vector<std::string> quiet; // the arguments that keep a Custom one from asking, where its maker is known
    std::string remover;            // the uninstaller it leaves behind, where that is known
    std::optional<mac_apps::CodeSign::Signer> signer; // checked, on a Mac
    std::optional<Program> program;
    std::optional<pictures::Picture> picture; // what it shows itself with, for the software catalogue
    std::vector<std::string> platforms;       // it can be made for, the likeliest first
    std::vector<std::string> starters;        // Folder: what is at its top that can be started, the likeliest first
    std::vector<std::string> notes;           // what whoever packages it should know
    std::vector<std::shared_ptr<const base::ScratchDir>> unpacked; // hold `path` when it was found in something else

    bool in(Kind k) const { return kind == k; }
};

} // namespace updraft::packager
