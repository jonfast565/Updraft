#include "MacSystem.h"

#include "Hfs.h"
#include "MacFile.h"
#include "MacFolders.h"

#include <cstring>
#include <Gestalt.h>

namespace updraft::macos9
{

namespace
{

constexpr OSType kApplications = 'apps';
constexpr OSType kTrash = 'trsh';

}

long MacSystem::version()
{
#ifdef UPDRAFT_TEST_SYSTEM6 // to try on a newer Mac what is done on System 6
    return 0x0608;
#endif

    static const long found = []
    {
        std::int32_t v = 0;

        return Gestalt('sysv', &v) == noErr ? long(v) : 0x0604L;
    }();

    return found;
}

bool MacSystem::has(OSType what)
{
    std::int32_t v = 0;

    return Gestalt(what, &v) == noErr && v != 0;
}

bool MacSystem::color()
{
#ifdef UPDRAFT_TEST_SYSTEM6
    return false;
#endif

    static const bool there = []
    {
        std::int32_t v = 0;

        return Gestalt('qd  ', &v) == noErr && v >= 0x100;
    }();

    return there;
}

bool MacSystem::codeCache()
{
    std::int32_t processor = 0; // 1 is the 68000, 3 the 68020

    return Gestalt('proc', &processor) == noErr && processor >= 3;
}

bool MacSystem::systemFolder(short* volume, long* id)
{
    HParamBlockRec pb;

    std::memset(&pb, 0, sizeof pb);

    if (PBHGetVInfoSync(&pb) != noErr)
    {
        return false; // the disk with the System is the first in the list
    }

    pb.volumeParam.ioVolIndex = 1;

    if (PBHGetVInfoSync(&pb) != noErr)
    {
        return false;
    }

    *volume = pb.volumeParam.ioVRefNum;
    *id = pb.volumeParam.ioVFndrInfo[0];

    return *id != 0;
}

bool MacSystem::atTop(const char* name, short* volume, long* id, short disk)
{
    long system = 0;
    if (disk != kSystemDisk)
    {
        *volume = disk;
    }
    else if (!systemFolder(volume, &system))
    {
        return false;
    }

    FSSpec spec;
    Str255 text;

    MacFile::pstring(name, text);

    if (const OSErr error = Hfs::spec(*volume, MacFolders::kTopFolder, text, &spec); error == fnfErr)
    {
        return Hfs::makeFolder(spec, id) == noErr;
    }
    else if (error != noErr)
    {
        return false;
    }

    CInfoPBRec pb;

    std::memset(&pb, 0, sizeof pb);
    pb.dirInfo.ioNamePtr = spec.name;
    pb.dirInfo.ioVRefNum = spec.vRefNum;
    pb.dirInfo.ioDrDirID = spec.parID;

    if (PBGetCatInfoSync(&pb) != noErr || !(pb.hFileInfo.ioFlAttrib & 0x10))
    {
        return false;
    }

    *id = pb.dirInfo.ioDrDirID;

    return true;
}

bool MacSystem::folder(OSType type, short* volume, long* id, short disk)
{
    std::int16_t v = 0;
    std::int32_t found = 0;
    if (!before7() && FindFolder(disk, type, type != kApplications, &v, &found) == noErr)
    {
        *volume = v;
        *id = found;

        return true;
    }

    if (type == kApplications)
    {
        return atTop("Applications", volume, id, disk);
    }

    if (!before7())
    {
        return false;
    }

    if (type == kTrash)
    {
        return atTop("Replaced Applications", volume, id, disk);
    }

    return (type == 'macs' || type == 'pref' || type == 'temp') && systemFolder(volume, id);
}

} // namespace updraft::macos9
