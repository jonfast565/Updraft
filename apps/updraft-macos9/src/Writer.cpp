#include "Writer.h"

#include "Hfs.h"
#include "MacFolder.h"
#include "updraft/stuffit/StuffIt.h"

#include <cstdint>

namespace updraft::macos9
{

std::string Writer::begin(const legacy::StuffIt::Entry& e)
{
    const std::string unwritten = "Cannot write " + e.path.back();

    if (e.path.back().size() > MacFolder::kLongestName)
    {
        return "This name is too long for Mac OS 9: " + e.path.back();
    }

    m_folders.resize(e.path.size());

    const MacFolder in = m_folders.back();

    if (in.item(e.path.back(), &m_file) != fnfErr)
    {
        return unwritten; // two of the same name
    }

    if (!e.folder)
    {
        return Hfs::create(m_file, e.creator, e.type) == noErr ? std::string() : unwritten;
    }

    std::int32_t made = 0;

    if (Hfs::makeFolder(m_file, &made) != noErr)
    {
        return unwritten;
    }

    m_folders.push_back({ in.volume, made });
    return describe(e) ? std::string() : unwritten;
}

bool Writer::describe(const legacy::StuffIt::Entry& e)
{
    // only true where it came from
    constexpr unsigned short kOnDesk = 0x0001;
    constexpr unsigned short kPlaced = 0x0100;
    CInfoPBRec pb = {};

    const auto here = [&]
    {
        pb.hFileInfo.ioNamePtr = m_file.name;
        pb.hFileInfo.ioVRefNum = m_file.vRefNum;
        pb.hFileInfo.ioDirID = m_file.parID;
    };

    here();

    if (PBGetCatInfoSync(&pb) != noErr)
    {
        return false;
    }

    const auto flags = static_cast<unsigned short>(e.finderFlags & ~(kOnDesk | kPlaced));
    if (e.folder)
    {
        pb.dirInfo.ioDrUsrWds.frFlags = flags;
    }
    else
    {
        pb.hFileInfo.ioFlFndrInfo.fdFlags = flags;
    }

    if (e.modified != 0 && !e.folder)
    {
        pb.hFileInfo.ioFlMdDat = e.modified;
    }

    here(); // the call before put the thing's own number there
    return PBSetCatInfoSync(&pb) == noErr;
}

} // namespace updraft::macos9
