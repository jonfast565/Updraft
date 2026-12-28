#include "MacFile.h"

#include "Hfs.h"
#include "OpenFork.h"

#include <algorithm>
#include <cstring>

namespace updraft::macos9
{

namespace
{

constexpr long kRootParent = 1; // the parent of every volume's top folder
constexpr long kRootFolder = 2;

}

void MacFile::pstring(const std::string& s, Str255 out)
{
    out[0] = static_cast<unsigned char>(std::min<std::size_t>(s.size(), 255));
    std::memcpy(out + 1, s.data(), out[0]);
}

OSErr MacFile::spec(const std::string& path, FSSpec* out)
{
    if (path.empty() || path.size() > 254)
    {
        return bdNamErr;
    }

    Str255 name;

    pstring(path.find(':') == std::string::npos ? path + ":" : path,
            name); // a disk: without a colon the system looks in the current folder
    return Hfs::spec(0, 0, name, out);
}

std::unique_ptr<legacy::Stream> MacFile::open(const FSSpec& where, Fork fork, bool write)
{
    short ref = 0;

    if (Hfs::open(where, fork == Fork::Resource, write, &ref) != noErr)
    {
        return nullptr;
    }

    if (!write || SetEOF(ref, 0) == noErr)
    {
        return std::make_unique<OpenFork>(ref, where.vRefNum, write);
    }

    FSClose(ref);
    return nullptr;
}

bool MacFile::isFolder(const std::string& path)
{
    FSSpec fsSpec;

    if (spec(path, &fsSpec) != noErr)
    {
        return false;
    }

    CInfoPBRec pb = {};
    pb.hFileInfo.ioNamePtr = fsSpec.name;
    pb.hFileInfo.ioVRefNum = fsSpec.vRefNum;
    pb.hFileInfo.ioDirID = fsSpec.parID;

    return PBGetCatInfoSync(&pb) == noErr && (pb.hFileInfo.ioFlAttrib & 0x10);
}

std::int64_t MacFile::dataSize(const FSSpec& where)
{
    FSSpec spec = where;
    CInfoPBRec pb = {};
    pb.hFileInfo.ioNamePtr = spec.name;
    pb.hFileInfo.ioVRefNum = spec.vRefNum;
    pb.hFileInfo.ioDirID = spec.parID;

    return PBGetCatInfoSync(&pb) == noErr && !(pb.hFileInfo.ioFlAttrib & 0x10) ? pb.hFileInfo.ioFlLgLen : -1;
}

bool MacFile::makeFolder(const std::string& path)
{
    if (path.find(':') == std::string::npos)
    {
        return isFolder(path + ":"); // a disk
    }

    if (isFolder(path))
    {
        return true;
    }

    const std::size_t cut = path.rfind(':');
    FSSpec fsSpec;
    long made;

    return makeFolder(path.substr(0, cut)) && spec(path, &fsSpec) == fnfErr && Hfs::makeFolder(fsSpec, &made) == noErr;
}

bool MacFile::remove(const std::string& path)
{
    FSSpec fsSpec;

    return spec(path, &fsSpec) == noErr && Hfs::remove(fsSpec) == noErr;
}

bool MacFile::rename(const std::string& from, const std::string& to) // within one folder; elsewhere the caller copies
{
    if (from.substr(0, from.rfind(':')) != to.substr(0, to.rfind(':')))
    {
        return false;
    }

    FSSpec fsSpec;
    Str255 name;

    pstring(to.substr(to.rfind(':') + 1), name);
    return spec(from, &fsSpec) == noErr && Hfs::rename(fsSpec, name) == noErr &&
           FlushVol(nullptr, fsSpec.vRefNum) == noErr;
}

bool MacFile::folderId(const std::string& path, long* id)
{
    FSSpec fsSpec;

    if (path.find(':') == std::string::npos)
    {
        *id = kRootFolder;

        return true;
    }

    if (spec(path, &fsSpec) != noErr)
    {
        return false;
    }

    CInfoPBRec pb = {};
    pb.dirInfo.ioNamePtr = fsSpec.name;
    pb.dirInfo.ioVRefNum = fsSpec.vRefNum;
    pb.dirInfo.ioDrDirID = fsSpec.parID;

    if (PBGetCatInfoSync(&pb) != noErr)
    {
        return false;
    }

    *id = pb.dirInfo.ioDrDirID;

    return true;
}

bool MacFile::carry(const std::string& from, const std::string& to)
{
    const std::string there =
        from.substr(0, from.rfind(':') + 1) + to.substr(to.rfind(':') + 1); // still in its folder, with its new name
    FSSpec file;
    long folder = 0;

    if (!rename(from, there))
    {
        return false;
    }

    if (spec(there, &file) == noErr && folderId(to.substr(0, to.rfind(':')), &folder) &&
        Hfs::move(file, folder) == noErr)
    {
        return FlushVol(nullptr, file.vRefNum) == noErr;
    }

    rename(there, from);
    return false;
}

std::vector<legacy::Host::Listed> MacFile::list(const std::string& folder)
{
    std::vector<legacy::Host::Listed> out;
    FSSpec fsSpec;

    if (spec(folder, &fsSpec) != noErr)
    {
        return out;
    }

    Str255 name;
    CInfoPBRec pb = {};
    pb.dirInfo.ioNamePtr = fsSpec.name;
    pb.dirInfo.ioVRefNum = fsSpec.vRefNum;
    pb.dirInfo.ioDrDirID = fsSpec.parID;

    if (PBGetCatInfoSync(&pb) != noErr || !(pb.hFileInfo.ioFlAttrib & 0x10))
    {
        return out;
    }

    const long id = pb.dirInfo.ioDrDirID;
    for (short i = 1; i < 32767; ++i)
    {
        pb = {};
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = fsSpec.vRefNum;
        pb.hFileInfo.ioDirID = id; // the call puts the file's own number here, so it is set each time
        pb.hFileInfo.ioFDirIndex = i;

        if (PBGetCatInfoSync(&pb) != noErr)
        {
            break;
        }

        const bool alias = pb.hFileInfo.ioFlFndrInfo.fdFlags & 0x8000;
        if (!(pb.hFileInfo.ioFlAttrib & 0x10) && !alias)
        {
            out.push_back(
            {
                text(name), std::int64_t(pb.hFileInfo.ioFlLgLen),
                std::int64_t(static_cast<unsigned long>(pb.hFileInfo.ioFlMdDat))
            });
        }
    }

    return out;
}

std::string MacFile::pathOf(FSSpec s)
{
    std::string path = text(s.name);

    for (long folder = s.parID; folder != kRootParent;)
    {
        Str255 name = {};
        CInfoPBRec pb = {};
        pb.dirInfo.ioNamePtr = name;
        pb.dirInfo.ioVRefNum = s.vRefNum;
        pb.dirInfo.ioDrDirID = folder;
        pb.dirInfo.ioFDirIndex = -1; // the folder itself, by its number

        if (PBGetCatInfoSync(&pb) != noErr)
        {
            return {};
        }

        path = text(name) + ":" + path;

        if (folder == kRootFolder)
        {
            break;
        }

        folder = pb.dirInfo.ioDrParID;
    }

    return path;
}

} // namespace updraft::macos9
