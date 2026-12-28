#include "MacFolder.h"

#include "Hfs.h"
#include "MacFile.h"

namespace updraft::macos9
{

OSErr MacFolder::item(const std::string& name, FSSpec* out) const
{
    if (name.empty() || name.size() > kLongestName)
    {
        return bdNamErr;
    }

    Str255 text;

    MacFile::pstring(name, text);
    return Hfs::spec(volume, id, text, out);
}

std::string MacFolder::path() const
{
    std::string out;

    for (long at = id; at != 1;)
    {
        // 1: above the disk itself
        Str255 name = {};
        CInfoPBRec pb = {};
        pb.dirInfo.ioNamePtr = name;
        pb.dirInfo.ioVRefNum = volume;
        pb.dirInfo.ioDrDirID = at;
        pb.dirInfo.ioFDirIndex = -1; // by number

        if (PBGetCatInfoSync(&pb) != noErr)
        {
            return {};
        }

        out = MacFile::text(name) + (out.empty() ? "" : ":") + out;
        at = pb.dirInfo.ioDrParID;
    }

    return out;
}

bool MacFolder::enter(const std::string& name, MacFolder* out) const
{
    FSSpec spec;

    if (item(name, &spec) != noErr)
    {
        return false;
    }

    CInfoPBRec pb = {};
    pb.dirInfo.ioNamePtr = spec.name;
    pb.dirInfo.ioVRefNum = spec.vRefNum;
    pb.dirInfo.ioDrDirID = spec.parID;

    if (PBGetCatInfoSync(&pb) != noErr || !isFolder(pb))
    {
        return false;
    }

    *out = { spec.vRefNum, pb.dirInfo.ioDrDirID };

    return true;
}

bool MacFolder::at(short index, FSSpec* out, CInfoPBRec* about) const
{
    *out = {};
    *about = {};
    about->hFileInfo.ioNamePtr = out->name;
    about->hFileInfo.ioVRefNum = volume;
    about->hFileInfo.ioDirID = id;
    about->hFileInfo.ioFDirIndex = index;
    out->vRefNum = volume;
    out->parID = id;

    return PBGetCatInfoSync(about) == noErr;
}

bool MacFolder::empty() const
{
    FSSpec spec;
    CInfoPBRec about;
    while (at(1, &spec, &about))
    {
        // the next one moves up
        if (isFolder(about) && !MacFolder{ volume, about.dirInfo.ioDrDirID }.empty())
        {
            return false;
        }

        Hfs::unlock(spec);

        if (Hfs::remove(spec) != noErr)
        {
            return false;
        }
    }

    return true;
}

} // namespace updraft::macos9
