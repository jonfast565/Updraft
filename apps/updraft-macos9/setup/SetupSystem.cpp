#include "SetupSystem.h"

#include "FileVersion.h"
#include "KeeperApp.h"
#include "Mac9Computer.h"
#include "Mac9Files.h"
#include "MacApplication.h"
#include "MacFile.h"
#include "MacFolder.h"
#include "MacPrograms.h"
#include "MacSystem.h"

#include <algorithm>
#include <Files.h>
#include <Gestalt.h>

namespace updraft::macos9
{

// A Mac with both clients would keep two records of one folder.
std::string SetupSystem::refusal() const
{
#if defined(__m68k__) && !defined(UPDRAFT_TEST_SYSTEM6)
    constexpr long kPowerPC = 2;
    long kind = 0;
    if (Gestalt('sysa', &kind) == noErr && kind == kPowerPC)
    {
        return "This Mac has a PowerPC. Use the installer for PowerPC.";
    }
#endif

    return {};
}

bool SetupSystem::usable(const HParamBlockRec& about)
{
    constexpr unsigned short kLocked = 0x8080; // by the disk itself, or by a program
    const bool local = about.volumeParam.ioVDRefNum < 0 && about.volumeParam.ioVFSID == 0;

    return local && !(static_cast<unsigned short>(about.volumeParam.ioVAtrb) & kLocked);
}

std::vector<std::string> SetupSystem::disks()
{
    std::vector<std::string> out;

    for (short i = 1; i <= 32; ++i)
    {
        Str255 name = {};
        HParamBlockRec pb = {};
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = i;

        if (PBHGetVInfoSync(&pb) != noErr)
        {
            break;
        }

        if (usable(pb))
        {
            out.push_back(MacFile::text(name));
        }
    }

    return out;
}

// The Applications folder is only looked for: a disk that is not chosen after all gets none.
std::string SetupSystem::folderOn(const std::string& disk)
{
    FSSpec top;
    MacFolder at;
    if (!MacSystem::before7() && MacFile::spec(disk + ":", &top) == noErr &&
        FindFolder(top.vRefNum, 'apps', false, &at.volume, &at.id) == noErr)
    {
        return at.path() + ":Updraft";
    }

    return disk + ":Applications:Updraft";
}

// The Desktop database knows it wherever somebody put it, but also copies that nobody uses.
std::string SetupSystem::known(const std::string& disk)
{
    FSSpec top;
    Str255 none = {};

    if (MacSystem::before7() || MacFile::spec(disk + ":", &top) != noErr)
    {
        return {};
    }

    DTPBRec desk = {};
    desk.ioNamePtr = none;
    desk.ioVRefNum = top.vRefNum;

    if (PBDTGetPath(&desk) != noErr)
    {
        return {};
    }

    constexpr short kMost = 16;
    for (short i = 0; i < kMost; ++i)
    {
        Str255 name = {};

        desk.ioNamePtr = name;
        desk.ioIndex = i;
        desk.ioFileCreator = MacFile::kCreator;

        if (PBDTGetAPPLSync(&desk) != noErr)
        {
            return {};
        }

        const std::string folder = MacFolder{ top.vRefNum, desk.ioAPPLParID }.path();
        const bool thrownAway = folder.find(":Trash") != std::string::npos;
        if (MacFile::text(name) == kClient && !folder.empty() && !thrownAway &&
            !FileVersion::of(folder + ":" + kClient).empty())
        {
            return folder;
        }
    }

    return {};
}

std::string SetupSystem::folder() const
{
    const std::vector<std::string> all = disks();

    for (const std::string& disk : all)
    {
        const std::string usual = folderOn(disk);
        const std::string there = installed(usual).empty() ? known(disk) : usual;
        if (!there.empty())
        {
            return there;
        }
    }

    return all.empty() ? std::string() : folderOn(all.front());
}

std::string SetupSystem::folderProblem(const std::string& folder) const
{
    constexpr std::size_t kLongest = 180; // a path has at most 255 characters, and the client's own files go below it

    const std::vector<std::string> all = disks();
    if (std::find(all.begin(), all.end(), folder.substr(0, folder.find(':'))) == all.end())
    {
        return "There is no disk of this Mac to install it on.";
    }

    return folder.size() > kLongest ? "This path is too long." : "";
}

std::string SetupSystem::installed(const std::string& folder) const
{
    return FileVersion::of(folder + ":" + kClient);
}

std::string SetupSystem::fleetFile() const
{
    for (const char* name : { ":config.jsn", ":config.json" })
    {
        FSSpec file;
        const std::string path = Mac9Files::programFolder() + name;
        if (MacFile::spec(path, &file) == noErr && MacFile::dataSize(file) >= 0)
        {
            return path;
        }
    }

    return {};
}

// As a CD is: then its Apple menu and its Startup Items stay as they are.
bool SetupSystem::systemLocked()
{
    MacFolder at;
    HParamBlockRec pb = {};

    if (MacSystem::before7() || !MacSystem::folder('macs', &at.volume, &at.id))
    {
        return false;
    }

    pb.volumeParam.ioVRefNum = at.volume;
    return PBHGetVInfoSync(&pb) == noErr && !usable(pb);
}

std::string SetupSystem::noStart() const
{
    return MacSystem::before7() ? "System 6 has no Startup Items folder."
           : systemLocked()     ? "This Mac started from a locked disk."
                                : "";
}

// The folder for temporary files can't be seen there, and a restart empties it.
std::string SetupSystem::logFolder() const
{
    return Mac9Files::programFolder();
}

// A package has no place for an alias in Startup Items: those sections are only remembered.
std::vector<std::string> SetupSystem::sections(bool starts) const
{
    std::vector<std::string> out{ starts ? "SEC_START_ELSEWHERE" : "SEC_NO_START_ELSEWHERE" };

    if (!MacSystem::before7() && !systemLocked())
    {
        out.emplace_back("SEC_APPLE_MENU");
    }

    return out;
}

// Before System 7 nobody can be asked: a file that is open can't be replaced then, and everything is put back.
std::string SetupSystem::stop(const std::string&)
{
    if (MacSystem::before7())
    {
        return {};
    }

    KeeperApp::leave(); // first: it would open the client again

    constexpr int kTries = 20;
    MacPrograms programs;
    Mac9Computer computer;
    bool asked = false;
    for (int i = 0; i < kTries; ++i)
    {
        const auto all = programs.list({});

        const auto isClient = [](const legacy::Program& p)
        {
            return p.name == kClient;
        };

        const auto open = std::find_if(all->begin(), all->end(), isClient);

        if (open == all->end())
        {
            return {};
        }

        if (!asked)
        {
            programs.end(*open, false);
        }

        asked = true;
        computer.wait(500);
    }

    return "Quit Updraft first.";
}

std::string SetupSystem::prepare(const std::string& folder)
{
    const std::string above = folder.substr(0, folder.rfind(':'));
    const bool there = above.find(':') == std::string::npos || MacFile::isFolder(above) || MacFile::makeFolder(above);

    return there && MacFile::makeFolder(folder) ? "" : "Cannot make the folder " + folder;
}

std::string SetupSystem::proof(const std::string& folder, const std::string& version)
{
    return installed(folder) == version ? "" : "Updraft was not copied whole.";
}

std::string SetupSystem::removeAlias(const char* name)
{
    constexpr unsigned short kIsAlias = 0x8000;
    const std::string path = KeeperApp::alias(name);
    FSSpec file;
    FInfo info = {};

    if (path.empty() || MacFile::spec(path, &file) != noErr)
    {
        return {};
    }

    if (FSpGetFInfo(&file, &info) != noErr || !(info.fdFlags & kIsAlias))
    {
        return std::string("There is something else called ") + name + " in Startup Items.";
    }

    return MacFile::remove(path) ? "" : "Cannot change the Startup Items folder.";
}

std::string SetupSystem::settle(const std::string& folder, bool starts)
{
    const std::string path = KeeperApp::alias(kClient);

    removeAlias(KeeperApp::kName);

    const std::string why = removeAlias(kClient);
    if (!starts || !why.empty() || path.empty())
    {
        return starts ? why : std::string();
    }

    legacy::Shortcut alias;
    alias.path = path;
    alias.target = folder + ":" + kClient;

    const std::string trouble = Mac9Computer().makeShortcut(alias);

    return trouble.empty() ? KeeperApp::settle(folder) : trouble;
}

// One program can't open another there.
std::string SetupSystem::advice() const
{
    return MacSystem::before7() ? "Open it from its folder." : std::string();
}

void SetupSystem::unsettle(const std::string&)
{
    removeAlias(KeeperApp::kName);
    removeAlias(kClient);
}

std::string SetupSystem::open(const std::string& folder)
{
    FSSpec file;

    if (MacFile::spec(folder + ":" + kClient, &file) != noErr)
    {
        return "Updraft is not there.";
    }

    return MacApplication::start(file).error;
}

} // namespace updraft::macos9
