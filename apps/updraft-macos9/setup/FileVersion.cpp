#include "FileVersion.h"

#include "MacFile.h"

#include <Resources.h>

namespace updraft::macos9
{

void FileVersion::look(short volume, long folder)
{
    WDPBRec pb = {};
    pb.ioVRefNum = volume;
    pb.ioWDDirID = folder;

    PBHSetVolSync(&pb);
}

// OpenRFPerm is the one that every system has. It looks in the folder that is set.
std::string FileVersion::of(const std::string& path)
{
    FSSpec file;

    if (MacFile::spec(path, &file) != noErr || MacFile::dataSize(file) < 0)
    {
        return {};
    }

    const short ours = CurResFile();
    WDPBRec before = {};

    PBHGetVolSync(&before);
    look(file.vRefNum, file.parID);
    SetResLoad(false); // none of its code

    const short opened = OpenRFPerm(file.name, 0, fsRdPerm);

    SetResLoad(true);
    look(before.ioWDVRefNum, before.ioWDDirID);

    if (opened == -1)
    {
        UseResFile(ours);
        return {};
    }

    constexpr long kText = 6; // after the numbers and the country
    std::string out;

    UseResFile(opened);

    const Handle about = Get1Resource('vers', 1);
    if (about && GetHandleSize(about) > kText + reinterpret_cast<unsigned char*>(*about)[kText])
    {
        out = MacFile::text(reinterpret_cast<unsigned char*>(*about) + kText);
    }

    if (opened != ours)
    {
        CloseResFile(opened);
    }

    UseResFile(ours);
    return out;
}

} // namespace updraft::macos9
