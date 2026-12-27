#include "MacArchive.h"

#include "MacFile.h"
#include "MacSystem.h"
#include "updraft/legacy/Progress.h"
#include "updraft/legacy/Charset.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace updraft::macos9
{

using legacy::Payload;
using legacy::StuffIt;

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
    { // 1: above the disk itself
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
    FSSpec s;

    if (item(name, &s) != noErr)
    {
        return false;
    }

    CInfoPBRec pb = {};
    pb.dirInfo.ioNamePtr = s.name;
    pb.dirInfo.ioVRefNum = s.vRefNum;
    pb.dirInfo.ioDrDirID = s.parID;

    if (PBGetCatInfoSync(&pb) != noErr || !isFolder(pb))
    {
        return false;
    }

    *out = { s.vRefNum, pb.dirInfo.ioDrDirID };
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
    FSSpec s;
    CInfoPBRec about;
    while (at(1, &s, &about))
    { // the next one moves up
        if (isFolder(about) && !MacFolder{ volume, about.dirInfo.ioDrDirID }.empty())
        {
            return false;
        }

        Hfs::unlock(s);

        if (Hfs::remove(s) != noErr)
        {
            return false;
        }
    }

    return true;
}

namespace
{

// Writes what is in an archive below one folder. An archive is read from front to back, so the folders entered last are the ones that count.
class Writer : public StuffIt::Sink
{
public:
    explicit Writer(const MacFolder& to)
        : m_folders{ to }
    {}

    std::string begin(const StuffIt::Entry& e) override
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

    std::unique_ptr<legacy::Stream> fork(const StuffIt::Entry&, StuffIt::Fork which) override
    {
        return MacFile::open(m_file, which == StuffIt::Fork::Data ? MacFile::Fork::Data : MacFile::Fork::Resource,
                             true);
    }

    std::string end(const StuffIt::Entry& e) override
    {
        return describe(e) ? std::string() : "Cannot write " + e.path.back();
    }

private:
    bool describe(const StuffIt::Entry& e) // Finder flags and date
    {
        constexpr unsigned short kOnDesk = 0x0001, kPlaced = 0x0100; // only true where it came from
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

    std::vector<MacFolder> m_folders;
    FSSpec m_file = {};
};

} // namespace

legacy::RunResult MacArchive::install(legacy::Host& host, const legacy::RunRequest& request,
                                      const std::function<void()>& tick)
{
    const auto failed = [](std::string why)
    {
        return legacy::RunResult{ legacy::RunResult::End::NotStarted, -1, std::move(why) };
    };

    const std::string path = request.folder + ":Unpacked";
    FSSpec spec;
    MacFolder work, area, apps;

    if (!MacFile::makeFolder(path) || MacFile::spec(path, &spec) != noErr)
    {
        return failed("Cannot create " + path);
    }

    work = { spec.vRefNum, spec.parID };

    if (!work.enter("Unpacked", &area) || !area.empty())
    {
        return failed("Cannot clear " + path);
    }

    std::string why = applications(request.applications, area, &apps);

    if (why.empty())
    {
        why = unpack(host, request, area, tick);
    }

    if (why.empty())
    {
        const std::vector<Payload::Item> items = list(area);
        if (const Payload::Item* item = Payload::pick(items, &why))
        {
            why = place(item->name, area, apps);
        }
    }

    area.empty();
    FlushVol(nullptr, area.volume);
    return why.empty() ? legacy::RunResult{ legacy::RunResult::End::Exited, 0, {} } : failed(why);
}

std::string MacArchive::unpack(legacy::Host& host, const legacy::RunRequest& request, const MacFolder& to,
                               const std::function<void()>& tick)
{
    const auto archive = legacy::Progress::counted(host, host.open(request.file, false), request.size);

    if (!archive)
    {
        return "Cannot open " + request.file;
    }

    Writer writer(to);
    return StuffIt::unpack(*archive, writer, {}, tick);
}

std::string MacArchive::applications(const std::string& wanted, const MacFolder& area, MacFolder* out)
{
    constexpr OSType kApplicationsFolder = 'apps'; // not in the compiler's headers
    if (wanted.empty())
    {
        short volume = 0;
        long id = 0;

        if (!MacSystem::folder(kApplicationsFolder, &volume, &id))
        {
            return "This Mac has no Applications folder";
        }

        *out = { volume, id };
    }
    else
    {
        FSSpec s;
        const std::string path = legacy::Charset::fromUtf8(wanted, legacy::Charset::Name::MacRoman);
        if (MacFile::spec(path, &s) != noErr || !MacFolder{ s.vRefNum, s.parID }.enter(MacFile::text(s.name), out))
        {
            return "There is no folder " + path;
        }
    }

    return out->volume == area.volume ? std::string()
                                      : "This client and the Applications folder must be on the same disk";
}

std::vector<Payload::Item> MacArchive::list(const MacFolder& folder)
{
    constexpr unsigned short kInvisible = 0x4000, kAlias = 0x8000;
    std::vector<Payload::Item> out;

    FSSpec s;
    CInfoPBRec about;
    for (short i = 1; folder.at(i, &s, &about); ++i)
    {
        using Kind = Payload::Kind;
        const std::string name = MacFile::text(s.name);
        const bool plain = !(about.hFileInfo.ioFlFndrInfo.fdFlags & (kInvisible | kAlias));
        Kind kind = Kind::Other;

        if (MacFolder::isFolder(about))
        {
            kind = holdsApplication({ folder.volume, about.dirInfo.ioDrDirID }) ? Kind::Folder : Kind::Other;
        }
        else if (plain && about.hFileInfo.ioFlFndrInfo.fdType == kApplication)
        {
            kind = Kind::Application;
        }

        out.push_back({ name, kind });
    }

    return out;
}

bool MacArchive::holdsApplication(const MacFolder& folder)
{
    FSSpec s;
    CInfoPBRec about;
    for (short i = 1; folder.at(i, &s, &about); ++i)
    {
        if (!MacFolder::isFolder(about) && about.hFileInfo.ioFlFndrInfo.fdType == kApplication)
        {
            return true;
        }
    }

    return false;
}

OSType MacArchive::creatorOf(const MacFolder& folder, const std::string& name)
{
    FSSpec s;
    FInfo info = {};
    return folder.item(name, &s) == noErr && Hfs::about(s, &info) == noErr && info.fdType == kApplication
               ? info.fdCreator
               : 0;
}

// Whether `name` in both is the same application, or a folder with the same one in it.
bool MacArchive::sameApplication(const MacFolder& a, const MacFolder& b, const std::string& name)
{
    if (const OSType creator = creatorOf(a, name))
    {
        return creator == creatorOf(b, name);
    }

    MacFolder x, y;

    if (!a.enter(name, &x) || !b.enter(name, &y))
    {
        return false;
    }

    FSSpec s;
    CInfoPBRec about;
    for (short i = 1; x.at(i, &s, &about); ++i)
    {
        const std::string inside = MacFile::text(s.name);
        if (const OSType creator = creatorOf(x, inside); creator && creator == creatorOf(y, inside))
        {
            return true;
        }
    }

    return false;
}

std::string MacArchive::place(const std::string& name, const MacFolder& from, const MacFolder& to)
{
    FSSpec made, there, trashed = {};

    if (from.item(name, &made) != noErr)
    {
        return "Cannot find " + name;
    }

    const bool replaces = to.item(name, &there) == noErr;

    if (replaces && !sameApplication(to, from, name))
    {
        return "Something else called " + name + " is in the Applications folder";
    }

    if (replaces && !toTrash(there, &trashed))
    {
        return "Cannot replace " + name + " (is it locked or open?)";
    }

    if (move(made, to))
    {
        return {};
    }

    if (replaces && move(trashed, to))
    { // as it was; in the Trash it may have got another name
        Str255 before;
        MacFile::pstring(name, before);

        if (to.item(MacFile::text(trashed.name), &there) == noErr && MacFile::text(there.name) != name)
        {
            Hfs::rename(there, before);
        }
    }

    return "Cannot write to the Applications folder";
}

bool MacArchive::move(const FSSpec& item, const MacFolder& to)
{
    return item.vRefNum == to.volume && Hfs::move(item, to.id) == noErr;
}

// Under a name that nothing in the Trash has yet: "Demo", "Demo 2", ...
bool MacArchive::toTrash(const FSSpec& item, FSSpec* there)
{
    short volume = 0;
    long id = 0;

    if (!MacSystem::folder(kTrashFolderType, &volume, &id, item.vRefNum))
    {
        return false;
    }

    const MacFolder trash{ volume, id }, home{ item.vRefNum, item.parID };
    const std::string name = MacFile::text(item.name);
    for (int n = 1; n < 100; ++n)
    {
        const std::string number = n == 1 ? std::string() : " " + std::to_string(n);
        const std::string other = name.substr(0, MacFolder::kLongestName - number.size()) + number;
        FSSpec moved = item, taken;

        if (trash.item(other, there) != fnfErr || (n > 1 && home.item(other, &taken) != fnfErr))
        {
            continue;
        }

        Str255 text, before;
        MacFile::pstring(other, text);
        MacFile::pstring(name, before);

        if (n > 1 && (Hfs::rename(moved, text) != noErr || home.item(other, &moved) != noErr))
        {
            return false;
        }

        if (move(moved, trash))
        {
            return true;
        }

        if (n > 1)
        {
            Hfs::rename(moved, before);
        }

        return false;
    }

    return false;
}

} // namespace updraft::macos9
