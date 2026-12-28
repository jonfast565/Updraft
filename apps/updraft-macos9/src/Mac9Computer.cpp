#include "Mac9Computer.h"

#include "MacApplication.h"
#include "MacFolder.h"
#include "Hfs.h"
#include "MacSystem.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/MacBinary.h"

#include <algorithm>
#include <vector>

#include <Events.h>
#include <Resources.h>
#include <iterator>

namespace updraft::macos9
{

using legacy::Computer;

bool Mac9Computer::about(const std::string& path, CInfoPBRec* out, FSSpec* spec)
{
    if (MacFile::spec(path, spec) != noErr)
    {
        return false;
    }

    *out = {};
    out->hFileInfo.ioNamePtr = spec->name;
    out->hFileInfo.ioVRefNum = spec->vRefNum;
    out->hFileInfo.ioDirID = spec->parID;

    return PBGetCatInfoSync(out) == noErr;
}

Computer::Kind Mac9Computer::kind(const std::string& path) const
{
    if (path.find(':') == std::string::npos)
    {
        return MacFile::isFolder(path + ":") ? Kind::Folder : Kind::None; // a disk
    }

    CInfoPBRec pb;

    FSSpec spec;
    if (!about(path, &pb, &spec))
    {
        return Kind::None;
    }

    return MacFolder::isFolder(pb) ? Kind::Folder : Kind::File;
}

bool Mac9Computer::removeFolder(const std::string& path) // the File Manager refuses one that is not empty
{
    return path.find(':') != std::string::npos && kind(path) == Kind::Folder && MacFile::remove(path);
}

std::optional<std::vector<std::string>> Mac9Computer::list(const std::string& path) const
{
    CInfoPBRec pb;
    FSSpec spec;

    if (!about(path.find(':') == std::string::npos ? path + ":" : path, &pb, &spec) || !MacFolder::isFolder(pb))
    {
        return std::nullopt;
    }

    const MacFolder folder
    {
        spec.vRefNum,
        pb.dirInfo.ioDrDirID
    };

    std::vector<std::string> out;

    for (short i = 1; folder.at(i, &spec, &pb); ++i)
    {
        out.push_back(MacFile::text(spec.name));
    }

    return out;
}

std::int64_t Mac9Computer::freeBytes(const std::string& path) const
{
    FSSpec spec;

    if (MacFile::spec(path.substr(0, path.find(':')) + ":", &spec) != noErr)
    {
        return -1;
    }

    HParamBlockRec pb = {};
    pb.volumeParam.ioVRefNum = spec.vRefNum;

    return PBHGetVInfoSync(&pb) == noErr ? std::int64_t(pb.volumeParam.ioVFrBlk) * pb.volumeParam.ioVAlBlkSiz
                                         : -1; // at most 2 GB, as it is told to old programs
}

std::map<std::string, std::string> Mac9Computer::places(bool) const
{
    const auto folder = [](OSType type)
    {
        MacFolder at;

        return MacSystem::folder(type, &at.volume, &at.id) ? at.path() : std::string();
    };

    const std::string apps = folder('apps');
    const std::string settings = folder('pref');
    const std::string system = folder('macs');
    const std::string menu = folder('amnu');
    std::map<std::string, std::string> out =
    {
        {
            "PROGRAMFILES",
            apps
        },
        {
            "PROGRAMFILES64",
            apps
        },
        {
            "APPDIR",
            apps
        },
        {
            "APPDATA",
            settings
        },
        {
            "LOCALAPPDATA",
            settings
        },
        {
            "PROGRAMDATA",
            settings
        },
        {
            "SMPROGRAMS",
            menu
        },
        {
            "DESKTOP",
            folder('desk')
        },
        {
            "TEMP",
            folder('temp')
        },
        {
            "HOME",
            system.substr(0, system.find(':'))
        }
    };

    for (auto i = out.begin(); i != out.end();)
    {
        i = i->second.empty() ? out.erase(i) : std::next(i);
    }

    return out;
}

std::string Mac9Computer::systemVersion() const // 0x0922
{
    const long version = MacSystem::version();

    return std::to_string((version >> 12 & 15) * 10 + (version >> 8 & 15)) + "." + std::to_string(version >> 4 & 15) +
           "." + std::to_string(version & 15);
}

void Mac9Computer::wait(int ms)
{
    EventRecord nothing;
    for (const std::uint32_t end = TickCount() + std::uint32_t(ms) * 60 / 1000; std::int32_t(end - TickCount()) > 0;)
    {
        WaitNextEvent(0, &nothing, 10, nullptr);
    }
}

bool Mac9Computer::wrapped(const std::string& file)
{
    FSSpec spec;

    if (MacFile::spec(file, &spec) != noErr)
    {
        return false;
    }

    const auto in = MacFile::open(spec, MacFile::Fork::Data, false);
    std::string head(legacy::MacBinary::kHeader, '\0');
    std::string why;

    return in && in->read(head.data(), head.size()) == std::ptrdiff_t(head.size()) &&
           legacy::MacBinary::parse(head, MacFile::dataSize(spec), &why);
}

std::string Mac9Computer::nameFor(const std::string& file, const std::string& name) const
{
    const bool ends = name.size() > 4 && base::Text::lower(name.substr(name.size() - 4)) == ".bin";

    return ends && wrapped(file) ? name.substr(0, name.size() - 4) : name;
}

bool Mac9Computer::copyFork(const FSSpec& from, const FSSpec& to, MacFile::Fork fork)
{
    const auto in = MacFile::open(from, fork, false);
    const auto out = MacFile::open(to, fork, true);
    std::vector<char> block(32 * 1024);
    std::ptrdiff_t n = in && out ? 1 : -1;

    while (n > 0)
    {
        n = in->read(block.data(), block.size());

        if (n > 0 && !out->write(block.data(), std::size_t(n)))
        {
            return false;
        }
    }

    return n == 0 && out->finish();
}

std::optional<bool> Mac9Computer::copy(const std::string& from, const std::string& to, bool fromPackage)
{
    if (fromPackage && !wrapped(from))
    {
        return std::nullopt; // plain bytes
    }

    FSSpec target;

    if (const OSErr error = MacFile::spec(to, &target); error == noErr && Hfs::remove(target) != noErr)
    {
        return false;
    }
    else if (error != noErr && error != fnfErr)
    {
        return false;
    }

    if (fromPackage)
    {
        return MacApplication::unpack(from, target, false).empty();
    }

    FSSpec source;
    FSSpec made;
    CInfoPBRec pb;
    CInfoPBRec at;

    if (!about(from, &pb, &source) || MacFolder::isFolder(pb))
    {
        return false;
    }

    const FInfo info = pb.hFileInfo.ioFlFndrInfo;

    if (Hfs::create(target, info.fdCreator, info.fdType) != noErr)
    {
        return false;
    }

    if (!copyFork(source, target, MacFile::Fork::Data) || !copyFork(source, target, MacFile::Fork::Resource) ||
        !about(to, &at, &made))
    {
        return false;
    }

    at.hFileInfo.ioFlFndrInfo = info;
    at.hFileInfo.ioFlCrDat = pb.hFileInfo.ioFlCrDat;
    at.hFileInfo.ioFlMdDat = pb.hFileInfo.ioFlMdDat;
    at.hFileInfo.ioNamePtr = made.name;
    at.hFileInfo.ioDirID = made.parID; // the call before put the file's number there
    return PBSetCatInfoSync(&at) == noErr && FlushVol(nullptr, made.vRefNum) == noErr;
}

std::string Mac9Computer::makeShortcut(const legacy::Shortcut& s)
{
    if (!s.arguments.empty())
    {
        return "This Mac passes no arguments to an application";
    }

    FSSpec target;
    FSSpec alias;
    CInfoPBRec pb;

    if (!about(s.target, &pb, &target))
    {
        return s.target + " is not there";
    }

    return MacFile::spec(s.path, &alias) == fnfErr ? aliasTo(target, &alias, pb) : "cannot write " + s.path;
}

// An alias is a file with one resource, a flag, and the kind of what it leads to.
std::string Mac9Computer::aliasTo(const FSSpec& where, FSSpec* alias, const CInfoPBRec& about)
{
    constexpr OSType kAlias = 'alis';
    constexpr OSType kToApplication = 'adrp';
    constexpr OSType kToFolder = 'fdrp';
    constexpr OSType kFinder = 'MACS';
    constexpr unsigned short kIsAlias = 0x8000;
    const std::string failed = "cannot write " + MacFile::text(alias->name);
    const bool folder = MacFolder::isFolder(about);
    const OSType kind = folder ? kToFolder : about.hFileInfo.ioFlFndrInfo.fdType;
    const OSType creator = folder ? kFinder : about.hFileInfo.ioFlFndrInfo.fdCreator;
    FSSpec target = where;
    AliasHandle record = nullptr;

    if (NewAlias(alias, &target, &record) != noErr || !record)
    {
        return failed;
    }

    FSpCreateResFile(alias, creator, kind == 'APPL' ? kToApplication : kind, 0);

    const short file = FSpOpenResFile(alias, fsRdWrPerm);

    if (file == -1)
    {
        return failed;
    }

    AddResource(reinterpret_cast<Handle>(record), kAlias, 0, alias->name); // from here on the file owns it

    const bool added = ResError() == noErr;

    CloseResFile(file);

    FInfo info = {};

    if (!added || FSpGetFInfo(alias, &info) != noErr)
    {
        return failed;
    }

    info.fdFlags |= kIsAlias;
    return FSpSetFInfo(alias, &info) == noErr ? std::string() : failed;
}

std::string Mac9Computer::lacks(std::string_view command) const
{
    if (command == "Symlink" || command == "Chmod")
    {
        return "Mac OS had neither links nor permissions";
    }

    if (command.find("Reg") != std::string_view::npos && command != "RebootRequired")
    {
        return "Mac OS had no registry";
    }

    return command == "ReadEnvStr" ? "Mac OS had no environment variables" : "";
}

} // namespace updraft::macos9
