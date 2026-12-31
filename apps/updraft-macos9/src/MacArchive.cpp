#include "MacArchive.h"

#include "Hfs.h"
#include "MacFile.h"
#include "MacFolder.h"
#include "MacSystem.h"
#include "updraft/legacy/Progress.h"
#include "updraft/stuffit/Charset.h"
#include "Writer.h"

namespace updraft::macos9
{

using legacy::Payload;
using legacy::StuffIt;

legacy::RunResult MacArchive::install(legacy::Host& host, const legacy::RunRequest& request,
                                      const std::function<void()>& tick)
{
    const auto failed = [](std::string why)
    {
        return legacy::RunResult{ legacy::RunResult::End::NotStarted, -1, std::move(why) };
    };

    const std::string path = request.folder + ":Unpacked";
    FSSpec spec;
    MacFolder work;
    MacFolder area;
    MacFolder apps;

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
        FSSpec spec;
        const std::string path = legacy::Charset::fromUtf8(wanted, legacy::Charset::Name::MacRoman);
        if (MacFile::spec(path, &spec) != noErr ||
            !MacFolder{ spec.vRefNum, spec.parID }.enter(MacFile::text(spec.name), out))
        {
            return "There is no folder " + path;
        }
    }

    return out->volume == area.volume ? std::string()
                                      : "This client and the Applications folder must be on the same disk";
}

std::vector<Payload::Item> MacArchive::list(const MacFolder& folder)
{
    constexpr unsigned short kInvisible = 0x4000;
    constexpr unsigned short kAlias = 0x8000;
    std::vector<Payload::Item> out;

    FSSpec spec;
    CInfoPBRec about;
    for (short i = 1; folder.at(i, &spec, &about); ++i)
    {
        using Kind = Payload::Kind;
        const std::string name = MacFile::text(spec.name);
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
    FSSpec spec;
    CInfoPBRec about;
    for (short i = 1; folder.at(i, &spec, &about); ++i)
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
    FSSpec spec;
    FInfo info = {};

    return folder.item(name, &spec) == noErr && Hfs::about(spec, &info) == noErr && info.fdType == kApplication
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

    MacFolder folder;
    MacFolder macFolder;

    if (!a.enter(name, &folder) || !b.enter(name, &macFolder))
    {
        return false;
    }

    FSSpec spec;
    CInfoPBRec about;
    for (short i = 1; folder.at(i, &spec, &about); ++i)
    {
        const std::string inside = MacFile::text(spec.name);
        if (const OSType creator = creatorOf(folder, inside); creator && creator == creatorOf(macFolder, inside))
        {
            return true;
        }
    }

    return false;
}

std::string MacArchive::place(const std::string& name, const MacFolder& from, const MacFolder& to)
{
    FSSpec made;
    FSSpec there;
    FSSpec trashed = {};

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
    {
        // as it was; in the Trash it may have got another name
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

    const MacFolder trash
    {
        volume,
        id
    };

    const MacFolder home
    {
        item.vRefNum,
        item.parID
    };

    const std::string name = MacFile::text(item.name);
    for (int n = 1; n < 100; ++n)
    {
        const std::string number = n == 1 ? std::string() : " " + std::to_string(n);
        const std::string other = name.substr(0, MacFolder::kLongestName - number.size()) + number;
        FSSpec moved = item;

        FSSpec taken;
        if (trash.item(other, there) != fnfErr || (n > 1 && home.item(other, &taken) != fnfErr))
        {
            continue;
        }

        Str255 text;
        Str255 before;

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
