// +--------------------------------------------------------------------------------------------------+
// | File:        Recipe.h                                                                            |
// | Description: How something found is going to be packaged: what the recogniser suggests, and      |
// |              whoever packages it may change.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager/Export.h"
#include "updraft/packager/Finding.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::packager
{

// How something found is going to be packaged: what the recogniser suggests, and whoever packages it may change.
struct UPDRAFT_PACKAGER_EXPORT Recipe
{
    enum class Way
    {
        Installer, // published as it is, and run by the agent: a vendor's installer
        Image,     // a Mac application, put on a disk image so that its links and signature stay whole
        Package,   // an Updraft package made here: files that are copied, and possibly one of them started
        AsIs,      // an Updraft package already
        // Installers that need no Updraft on the computer they are for:
        Deb,
        Rpm,
        MacPackage, // .pkg
        FilesImage, // .dmg with any files; Image is the one with an application
        Setup,      // .exe, our own small setup program
        Msi,        // for the whole computer, made with msitools
        StuffIt,    // .sit, for old Macs
    };

    Way way = Way::Package;
    std::string product;
    std::string name;
    std::string version;
    std::string platform;
    std::vector<std::string> arguments; // for the installer (instead of the usual ones), or for what is started
    bool attended = false;              // Installer: a person has to click through it
    std::string folder;                 // Package: an absolute path to install to; "" = the usual place
    std::string start;                  // Package: which of its files is run once they are in place; "" = none
    bool offer = true;                  // Package of a program: it can be found in the menu, or in a terminal
    std::string publisher;              // showsPublisher(): who it is from
    std::string signWith;               // signable(): the name of a certificate in the keychain; "" = unsigned
    std::string opens; // bare(), of a folder: which of its files is offered in the menu, or in a terminal; "" = none

    static Recipe suggest(const Finding& found);
    // What can be done with it on `platform`, the likeliest first. Never empty for one of its platforms.
    static std::vector<Way> ways(const Finding& found, const std::string& platform);

    // Whether it is an installer of the system's own kind, made here, that needs no Updraft where it is installed.
    static bool bare(Way way);

    bool bare() const { return bare(way); }

    // Whether an agent takes the result as it takes a vendor's installer: with a grant, and described by installer().
    bool asVendor() const
    {
        return way == Way::Installer || way == Way::Image || way == Way::MacPackage || way == Way::StuffIt ||
               way == Way::Msi || way == Way::Setup;
    }

    bool showsPublisher() const { return way == Way::Deb || way == Way::Rpm || way == Way::Msi || way == Way::Setup; }

    bool signable() const { return way == Way::MacPackage || way == Way::Image || way == Way::FilesImage; }

    bool hasFolder(const Finding& found) const; // it can be chosen where it is installed
    bool hasPlace() const;                      // what it installs can be found in a menu or a terminal

    // Why this computer can't make that, or "".
    static std::string unavailable(Way way);

    // What a way is called in a command and in what is kept of the last time: "upkg", "deb".
    static std::string wayId(Way way);

    std::string ending() const;       // of the file that is made: ".deb"; "" when it keeps the one it has
    std::string agentProblem() const; // why no agent can install the result, or ""

    enum class Field
    {
        Product,
        Name,
        Version,
        Platform,
        Arguments,
        Folder,
        Start,
        Publisher,
        Make
    };

    struct Problem
    {
        Field field;
        std::string text;
    };

    std::vector<Problem>
    problems(const Finding& found) const; // everything that has to change, one for each field at most
    std::optional<Problem> problem(const Finding& found) const; // the first of them
    // Arguments as they are typed: separated by spaces, with quotation marks around one that holds some. Nothing when
    // one is left open.
    static std::optional<std::vector<std::string>> readArguments(const std::string& typed);

    std::string usualFolder(const Finding& found) const; // as the machine will name it: "/Applications/Acme Notes"
    InstallerSpec installer(const Finding& found) const; // Installer and Image: what the signed manifest says
    // Whether `found` is a program people start, and where they will find it: "Start menu", "PATH" or "".
    static std::string offeredIn(const Finding& found, const std::string& platform);
    // The same for what this recipe makes: of a folder, for the file that is chosen in it.
    std::string offered(const Finding& found) const;

private:
    std::string argumentsProblem(const Finding& found) const;

    static bool forOldWindows(const std::string& platform);
    static std::vector<Way> bareWays(const Finding& found, const std::string& platform);
    static std::string offeredIn(const Program& program, const std::string& platform);
    static bool hasControl(const std::string& s);
    static bool isFolderOn(const std::string& os, const std::string& path);
};

} // namespace updraft::packager
