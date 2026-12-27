#include "MacFile.h"

#include "MacSystem.h"

#include <algorithm>
#include <cstring>

namespace updraft::macos9
{

namespace
{

constexpr long kRootParent = 1; // the parent of every volume's top folder
constexpr long kRootFolder = 2;

class OpenFork : public legacy::Stream
{
public:
    OpenFork(short ref, short volume, bool writing)
        : m_ref(ref),
          m_volume(volume),
          m_writing(writing)
    {}

    ~OpenFork() override
    {
        if (m_ref)
        {
            FSClose(m_ref);
        }
    }

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        long n = long(max);
        const OSErr e = FSRead(m_ref, &n, to);
        return e == noErr || e == eofErr ? n : -1;
    }

    bool write(const char* from, std::size_t count) override
    {
        long n = long(count);
        return FSWrite(m_ref, &n, from) == noErr && n == long(count);
    }

    bool finish() override
    {
        const bool closed = FSClose(m_ref) == noErr;
        m_ref = 0;
        return closed && (!m_writing || FlushVol(nullptr, m_volume) == noErr);
    }

private:
    short m_ref, m_volume;
    bool m_writing;
};

} // namespace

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
    FSSpec s;

    if (spec(path, &s) != noErr)
    {
        return false;
    }

    CInfoPBRec pb = {};
    pb.hFileInfo.ioNamePtr = s.name;
    pb.hFileInfo.ioVRefNum = s.vRefNum;
    pb.hFileInfo.ioDirID = s.parID;
    return PBGetCatInfoSync(&pb) == noErr && (pb.hFileInfo.ioFlAttrib & 0x10);
}

std::int64_t MacFile::dataSize(const FSSpec& where)
{
    FSSpec s = where;
    CInfoPBRec pb = {};
    pb.hFileInfo.ioNamePtr = s.name;
    pb.hFileInfo.ioVRefNum = s.vRefNum;
    pb.hFileInfo.ioDirID = s.parID;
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
    FSSpec s;
    long made;
    return makeFolder(path.substr(0, cut)) && spec(path, &s) == fnfErr && Hfs::makeFolder(s, &made) == noErr;
}

bool MacFile::remove(const std::string& path)
{
    FSSpec s;
    return spec(path, &s) == noErr && Hfs::remove(s) == noErr;
}

bool MacFile::rename(const std::string& from, const std::string& to) // within one folder; elsewhere the caller copies
{
    if (from.substr(0, from.rfind(':')) != to.substr(0, to.rfind(':')))
    {
        return false;
    }

    FSSpec s;
    Str255 name;
    pstring(to.substr(to.rfind(':') + 1), name);
    return spec(from, &s) == noErr && Hfs::rename(s, name) == noErr && FlushVol(nullptr, s.vRefNum) == noErr;
}

bool MacFile::folderId(const std::string& path, long* id)
{
    FSSpec s;

    if (path.find(':') == std::string::npos)
    {
        *id = kRootFolder;
        return true;
    }

    if (spec(path, &s) != noErr)
    {
        return false;
    }

    CInfoPBRec pb = {};
    pb.dirInfo.ioNamePtr = s.name;
    pb.dirInfo.ioVRefNum = s.vRefNum;
    pb.dirInfo.ioDrDirID = s.parID;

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
    FSSpec s;

    if (spec(folder, &s) != noErr)
    {
        return out;
    }

    Str255 name;
    CInfoPBRec pb = {};
    pb.dirInfo.ioNamePtr = s.name;
    pb.dirInfo.ioVRefNum = s.vRefNum;
    pb.dirInfo.ioDrDirID = s.parID;

    if (PBGetCatInfoSync(&pb) != noErr || !(pb.hFileInfo.ioFlAttrib & 0x10))
    {
        return out;
    }

    const long id = pb.dirInfo.ioDrDirID;
    for (short i = 1; i < 32767; ++i)
    {
        pb = {};
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = s.vRefNum;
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
