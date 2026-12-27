#include "MacSystem.h"

#include "MacFile.h"

#include <cstring>

#include <Gestalt.h>

namespace updraft::macos9
{

namespace
{

constexpr long kTopFolder = 2, kTopParent = 1;
constexpr OSType kApplications = 'apps', kTrash = 'trsh';

FSSpec* writable(const FSSpec& s)
{
    return const_cast<FSSpec*>(&s);
} // the calls take names as if they changed them

} // namespace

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

    FSSpec s;
    Str255 text;
    MacFile::pstring(name, text);

    if (const OSErr e = Hfs::spec(*volume, kTopFolder, text, &s); e == fnfErr)
    {
        return Hfs::makeFolder(s, id) == noErr;
    }
    else if (e != noErr)
    {
        return false;
    }

    CInfoPBRec pb;
    std::memset(&pb, 0, sizeof pb);
    pb.dirInfo.ioNamePtr = s.name;
    pb.dirInfo.ioVRefNum = s.vRefNum;
    pb.dirInfo.ioDrDirID = s.parID;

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

HParamBlockRec Hfs::block(const FSSpec& item)
{
    HParamBlockRec pb;
    std::memset(&pb, 0, sizeof pb);
    pb.fileParam.ioNamePtr = writable(item)->name;
    pb.fileParam.ioVRefNum = item.vRefNum;
    pb.fileParam.ioDirID = item.parID;
    return pb;
}

OSErr Hfs::spec(short volume, long folder, const unsigned char* path, FSSpec* out)
{
    if (MacSystem::before7())
    {
        return old(volume, folder, path, out);
    }

    return FSMakeFSSpec(volume, folder, path, out);
}

// `path` is one name in that folder, or a whole path when both are 0.
OSErr Hfs::old(short volume, long folder, const unsigned char* path, FSSpec* out)
{
    const std::string all = MacFile::text(path);
    const std::size_t last = all.rfind(':');
    std::memset(out, 0, sizeof *out);

    if (last == all.size() - 1 && last == all.find(':'))
    { // "Disk:"
        HParamBlockRec pb;
        std::memset(&pb, 0, sizeof pb);
        Str255 name;
        MacFile::pstring(all, name);
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = -1;

        if (PBHGetVInfoSync(&pb) != noErr)
        {
            return nsvErr;
        }

        MacFile::pstring(all.substr(0, last), name);
        std::memcpy(out->name, name, std::size_t(name[0]) + 1);
        out->vRefNum = pb.volumeParam.ioVRefNum;
        out->parID = kTopParent;
        return noErr;
    }

    FSSpec in = {};
    in.vRefNum = volume;
    in.parID = folder;
    const std::string leaf = last == std::string::npos ? all : all.substr(last + 1);

    if (leaf.size() >= sizeof out->name)
    {
        return bdNamErr;
    }

    if (last != std::string::npos)
    { // first the folder it is in
        const std::string parent = all.substr(0, last);
        Str255 text;
        MacFile::pstring(parent.find(':') == std::string::npos ? parent + ":" : parent, text);

        if (old(volume, folder, text, &in) != noErr)
        {
            return dirNFErr;
        }

        if (in.parID == kTopParent)
        {
            in.parID = kTopFolder;
        }
        else
        {
            CInfoPBRec pb;
            std::memset(&pb, 0, sizeof pb);
            pb.dirInfo.ioNamePtr = in.name;
            pb.dirInfo.ioVRefNum = in.vRefNum;
            pb.dirInfo.ioDrDirID = in.parID;

            if (PBGetCatInfoSync(&pb) != noErr || !(pb.hFileInfo.ioFlAttrib & 0x10))
            {
                return dirNFErr;
            }

            in.parID = pb.dirInfo.ioDrDirID;
        }
    }

    out->vRefNum = in.vRefNum;
    out->parID = in.parID;
    Str255 name;
    MacFile::pstring(leaf, name);
    std::memcpy(out->name, name, std::size_t(name[0]) + 1);
    CInfoPBRec pb;
    std::memset(&pb, 0, sizeof pb);
    pb.hFileInfo.ioNamePtr = name;
    pb.hFileInfo.ioVRefNum = in.vRefNum;
    pb.hFileInfo.ioDirID = in.parID;
    return PBGetCatInfoSync(&pb);
}

OSErr Hfs::open(const FSSpec& file, bool resources, bool write, short* ref)
{
    HParamBlockRec pb = block(file);
    pb.ioParam.ioPermssn = write ? fsRdWrPerm : fsRdPerm;
    const OSErr e = resources ? PBHOpenRFSync(&pb) : MacSystem::before7() ? PBHOpenSync(&pb) : PBHOpenDFSync(&pb);
    *ref = pb.ioParam.ioRefNum;
    return e;
}

OSErr Hfs::create(const FSSpec& file, OSType creator, OSType type)
{
    HParamBlockRec pb = block(file);
    if (const OSErr e = PBHCreateSync(&pb); e != noErr)
    {
        return e;
    }

    FInfo info = {};
    info.fdCreator = creator;
    info.fdType = type;
    return set(file, info);
}

OSErr Hfs::remove(const FSSpec& item)
{
    HParamBlockRec pb = block(item);
    return PBHDeleteSync(&pb);
}

OSErr Hfs::unlock(const FSSpec& item)
{
    HParamBlockRec pb = block(item);
    return PBHRstFLockSync(&pb);
}

OSErr Hfs::rename(const FSSpec& item, const unsigned char* name)
{
    HParamBlockRec pb = block(item);
    pb.ioParam.ioMisc = reinterpret_cast<decltype(pb.ioParam.ioMisc)>(const_cast<unsigned char*>(name));
    return PBHRenameSync(&pb);
}

OSErr Hfs::move(const FSSpec& item, long folder)
{
    CMovePBRec pb;
    std::memset(&pb, 0, sizeof pb);
    pb.ioNamePtr = writable(item)->name;
    pb.ioVRefNum = item.vRefNum;
    pb.ioDirID = item.parID;
    pb.ioNewDirID = folder;
    return PBCatMoveSync(&pb);
}

OSErr Hfs::makeFolder(const FSSpec& where, long* id)
{
    HParamBlockRec pb = block(where);
    const OSErr e = PBDirCreateSync(&pb);
    *id = pb.fileParam.ioDirID;
    return e;
}

OSErr Hfs::about(const FSSpec& file, FInfo* info)
{
    HParamBlockRec pb = block(file);
    const OSErr e = PBHGetFInfoSync(&pb);
    *info = pb.fileParam.ioFlFndrInfo;
    return e;
}

OSErr Hfs::set(const FSSpec& file, const FInfo& info)
{
    HParamBlockRec pb = block(file);

    if (const OSErr e = PBHGetFInfoSync(&pb); e != noErr)
    {
        return e; // the dates stay
    }

    pb.fileParam.ioDirID = file.parID; // the call before put the file's number there
    pb.fileParam.ioFlFndrInfo = info;
    return PBHSetFInfoSync(&pb);
}

} // namespace updraft::macos9
