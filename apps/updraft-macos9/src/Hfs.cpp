#include "Hfs.h"

#include "MacFile.h"
#include "MacFolders.h"
#include "MacSystem.h"

#include <cstring>
#include <Gestalt.h>

namespace updraft::macos9
{

namespace
{

constexpr long kTopParent = 1;

FSSpec* writable(const FSSpec& s)
{
    return const_cast<FSSpec*>(&s);
} // the calls take names as if they changed them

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

// `name` is "Disk:".
OSErr Hfs::disk(const std::string& name, FSSpec* out)
{
    HParamBlockRec pb;

    std::memset(&pb, 0, sizeof pb);

    Str255 text;

    MacFile::pstring(name, text);
    pb.volumeParam.ioNamePtr = text;
    pb.volumeParam.ioVolIndex = -1;

    if (PBHGetVInfoSync(&pb) != noErr)
    {
        return nsvErr;
    }

    MacFile::pstring(name.substr(0, name.size() - 1), text);
    std::memcpy(out->name, text, std::size_t(text[0]) + 1);
    out->vRefNum = pb.volumeParam.ioVRefNum;
    out->parID = kTopParent;
    return noErr;
}

// Afterwards in->vRefNum and in->parID are those of the folder `path`.
OSErr Hfs::enter(short volume, long folder, const std::string& path, FSSpec* in)
{
    Str255 text;

    MacFile::pstring(path.find(':') == std::string::npos ? path + ":" : path, text);

    if (old(volume, folder, text, in) != noErr)
    {
        return dirNFErr;
    }

    if (in->parID == kTopParent)
    {
        in->parID = MacFolders::kTopFolder;
        return noErr;
    }

    CInfoPBRec pb;

    std::memset(&pb, 0, sizeof pb);
    pb.dirInfo.ioNamePtr = in->name;
    pb.dirInfo.ioVRefNum = in->vRefNum;
    pb.dirInfo.ioDrDirID = in->parID;

    if (PBGetCatInfoSync(&pb) != noErr || !(pb.hFileInfo.ioFlAttrib & 0x10))
    {
        return dirNFErr;
    }

    in->parID = pb.dirInfo.ioDrDirID;
    return noErr;
}

// `path` is one name in that folder, or a whole path when both are 0.
OSErr Hfs::old(short volume, long folder, const unsigned char* path, FSSpec* out)
{
    const std::string all = MacFile::text(path);
    const std::size_t last = all.rfind(':');

    std::memset(out, 0, sizeof *out);

    if (last == all.size() - 1 && last == all.find(':'))
    {
        return disk(all, out);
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
    {
        // first the folder it is in
        const OSErr error = enter(volume, folder, all.substr(0, last), &in);
        if (error != noErr)
        {
            return error;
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
    const OSErr error = resources ? PBHOpenRFSync(&pb) : MacSystem::before7() ? PBHOpenSync(&pb) : PBHOpenDFSync(&pb);
    *ref = pb.ioParam.ioRefNum;

    return error;
}

OSErr Hfs::create(const FSSpec& file, OSType creator, OSType type)
{
    HParamBlockRec pb = block(file);
    if (const OSErr error = PBHCreateSync(&pb); error != noErr)
    {
        return error;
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
    const OSErr error = PBDirCreateSync(&pb);
    *id = pb.fileParam.ioDirID;

    return error;
}

OSErr Hfs::about(const FSSpec& file, FInfo* info)
{
    HParamBlockRec pb = block(file);
    const OSErr error = PBHGetFInfoSync(&pb);
    *info = pb.fileParam.ioFlFndrInfo;

    return error;
}

OSErr Hfs::set(const FSSpec& file, const FInfo& info)
{
    HParamBlockRec pb = block(file);

    if (const OSErr error = PBHGetFInfoSync(&pb); error != noErr)
    {
        return error; // the dates stay
    }

    pb.fileParam.ioDirID = file.parID; // the call before put the file's number there
    pb.fileParam.ioFlFndrInfo = info;
    return PBHSetFInfoSync(&pb);
}

} // namespace updraft::macos9
