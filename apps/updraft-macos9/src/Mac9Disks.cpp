#include "Mac9Disks.h"

#include "Hfs.h"
#include "Mac9Files.h"
#include "MacFolder.h"
#include "MacSystem.h"
#include "OpenFork.h"
#include "TypeOf.h"
#include "updraft/base/Text.h"
#include "WrappedFile.h"

#include <algorithm>
#include <iterator>

namespace updraft::macos9
{

using Kind = files::Entry::Kind;

namespace
{

constexpr std::int64_t k1970 = 2082844800; // seconds from 1904, when a Mac's time begins
constexpr unsigned short kAlias = 0x8000;
constexpr unsigned short kInvisible = 0x4000;
constexpr OSType kUnknown = '????';
constexpr unsigned char kLockedBit = 1;
// What a file from elsewhere is opened with.
constexpr TypeOf kTypes[] =
{
    {
        ".txt",
        'TEXT',
        'ttxt'
    },
    {
        ".htm",
        'TEXT',
        'MSIE'
    },
    {
        ".html",
        'TEXT',
        'MSIE'
    },
    {
        ".hqx",
        'TEXT',
        'SITx'
    },
    {
        ".sit",
        'SITD',
        'SITx'
    },
    {
        ".bin",
        'BINA',
        'SITx'
    },
    {
        ".zip",
        'ZIP ',
        'SITx'
    },
    {
        ".jpg",
        'JPEG',
        'ogle'
    },
    {
        ".jpeg",
        'JPEG',
        'ogle'
    },
    {
        ".gif",
        'GIFf',
        'ogle'
    },
    {
        ".png",
        'PNGf',
        'ogle'
    },
    {
        ".pdf",
        'PDF ',
        'CARO'
    },
    {
        ".mov",
        'MooV',
        'TVOD'
    }
};

}

std::string Mac9Disks::code(OSErr error)
{
    switch (error)
    {
    case noErr:
        return {};
    case fnfErr:
    case dirNFErr:
    case nsvErr:
        return "gone";
    case bdNamErr:
        return "name";
    case dupFNErr:
        return "exists";
    case fBsyErr:
    case opWrErr:
        return "in-use";
    case permErr:
    case wrPermErr:
    case wPrErr:
    case fLckdErr:
    case vLckdErr:
    case -5000: // a file server says no
        return "permission";
    case dskFulErr:
    case dirFulErr:
        return "full";
    default:
        return "failed";
    }
}

OSErr Mac9Disks::about(const std::string& path, CInfoPBRec* out, FSSpec* spec)
{
    if (const OSErr error = MacFile::spec(path, spec); error != noErr)
    {
        return error;
    }

    *out = {};
    out->hFileInfo.ioNamePtr = spec->name;
    out->hFileInfo.ioVRefNum = spec->vRefNum;
    out->hFileInfo.ioDirID = spec->parID;

    return PBGetCatInfoSync(out);
}

bool Mac9Disks::isMore(const CInfoPBRec& about)
{
    return about.hFileInfo.ioFlRLgLen > 0;
}

// The Mac's numbers for its files go with them wherever they are moved.
legacy::DiskCalls::Thing Mac9Disks::thing(const FSSpec& spec, const CInfoPBRec& about)
{
    const bool folder = MacFolder::isFolder(about);
    const unsigned short how = folder ? about.dirInfo.ioDrUsrWds.frFlags : about.hFileInfo.ioFlFndrInfo.fdFlags;
    const auto changed =
        std::int64_t(std::uint32_t(folder ? about.dirInfo.ioDrMdDat : about.hFileInfo.ioFlMdDat)) - k1970;
    Thing out;

    out.name = MacFile::text(spec.name);
    out.kind = folder ? Kind::Folder : how & kAlias ? Kind::Link : Kind::File;
    out.wrapped = out.kind == Kind::File && isMore(about);
    out.size = out.wrapped ? WrappedFile::size(about)
               : folder    ? 0
                           : std::uint64_t(std::uint32_t(about.hFileInfo.ioFlLgLen));
    out.changed = changed > 0 ? (changed - Mac9Files::secondsFromGmt()) * 1000 : 0;
    out.hidden = (how & kInvisible) != 0;

    out.id =
    {
        std::uint64_t(static_cast<unsigned short>(spec.vRefNum)) + 1,
        std::uint64_t(std::uint32_t(about.hFileInfo.ioDirID))
    };

    return out;
}

std::vector<legacy::DiskCalls::Thing> Mac9Disks::disks() const
{
    std::vector<Thing> out;

    for (short i = 1; i <= 64; ++i)
    {
        Str255 name = {};
        HParamBlockRec pb = {};
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = i;

        if (PBHGetVInfoSync(&pb) != noErr)
        {
            break;
        }

        Thing disk;
        disk.name = MacFile::text(name);
        disk.kind = Kind::Volume;
        disk.size = std::uint64_t(std::uint32_t(pb.volumeParam.ioVAlBlkSiz)) *
                    static_cast<unsigned short>(pb.volumeParam.ioVNmAlBlks);

        out.push_back(std::move(disk));
    }

    return out;
}

std::string Mac9Disks::walk(const std::string& path, const Each& each) const
{
    FSSpec spec;
    CInfoPBRec pb;

    if (const OSErr error = about(isDisk(path) ? path + ":" : path, &pb, &spec); error != noErr)
    {
        return code(error);
    }

    if (!MacFolder::isFolder(pb))
    {
        return "not-folder";
    }

    const MacFolder folder
    {
        spec.vRefNum,
        pb.dirInfo.ioDrDirID
    };

    for (short i = 1; i < 32767 && folder.at(i, &spec, &pb) && each(thing(spec, pb)); ++i)
    {
    }

    return {};
}

std::string Mac9Disks::look(const std::string& path, Thing* out) const
{
    FSSpec spec;
    CInfoPBRec pb;

    if (const OSErr error = about(isDisk(path) ? path + ":" : path, &pb, &spec); error != noErr)
    {
        return code(error);
    }

    *out = thing(spec, pb);
    out->kind = isDisk(path) ? Kind::Volume : out->kind;

    return {};
}

std::unique_ptr<legacy::Stream> Mac9Disks::read(const std::string& path, std::uint64_t from, std::string* why) const
{
    FSSpec spec;
    CInfoPBRec pb;
    short ref = 0;

    OSErr error = about(path, &pb, &spec);

    if (error == noErr && isMore(pb))
    {
        auto out = WrappedFile::open(spec, pb, from);

        *why = out ? "" : "in-use";

        return out;
    }

    if (error = error == noErr ? Hfs::open(spec, false, false, &ref) : error; error != noErr)
    {
        *why = code(error);

        return nullptr;
    }

    auto out = std::make_unique<OpenFork>(ref, spec.vRefNum, false);

    if (SetFPos(ref, fsFromStart, long(from)) != noErr)
    {
        *why = "failed";

        return nullptr;
    }

    return out;
}

std::unique_ptr<legacy::Stream> Mac9Disks::append(const std::string& path, std::string* why)
{
    FSSpec spec;
    short ref = 0;

    OSErr error = MacFile::spec(path, &spec);
    error = error == fnfErr ? Hfs::create(spec, MacFile::kCreator, kUnknown) : error;

    if (error = error == noErr ? Hfs::open(spec, false, true, &ref) : error; error != noErr)
    {
        *why = code(error);

        return nullptr;
    }

    auto out = std::make_unique<OpenFork>(ref, spec.vRefNum, true);

    if (SetFPos(ref, fsFromLEOF, 0) != noErr)
    {
        *why = "failed";

        return nullptr;
    }

    return out;
}

std::string Mac9Disks::makeFolder(const std::string& path)
{
    FSSpec spec;
    long made = 0;

    const OSErr error = MacFile::spec(path, &spec);

    return error == noErr ? "exists" : code(error == fnfErr ? Hfs::makeFolder(spec, &made) : error);
}

// To another folder it goes in two steps, the new name first, unless something there has it.
std::string Mac9Disks::rename(const std::string& from, const std::string& to)
{
    if (isDisk(from) || isDisk(to))
    {
        return "permission";
    }

    const std::string above = to.substr(0, to.rfind(':'));
    const std::string leaf = to.substr(to.rfind(':') + 1);
    FSSpec item;
    FSSpec folder;
    CInfoPBRec pb;
    Str255 name;

    OSErr error = MacFile::spec(from, &item);

    MacFile::pstring(leaf, name);

    if (error != noErr || from.substr(0, from.rfind(':')) == above)
    {
        return code(error == noErr ? Hfs::rename(item, name) : error);
    }

    if (error = about(isDisk(above) ? above + ":" : above, &pb, &folder); error != noErr)
    {
        return code(error);
    }

    if (folder.vRefNum != item.vRefNum)
    {
        return "volume";
    }

    const Str255* before = reinterpret_cast<const Str255*>(&item.name);
    const std::string old = MacFile::text(*before);
    const long there = pb.dirInfo.ioDrDirID;

    if (old != leaf)
    {
        if (error = Hfs::rename(item, name); error != noErr)
        {
            return code(error);
        }
    }

    FSSpec renamed = item;

    std::copy(name, name + name[0] + 1, renamed.name);
    error = Hfs::move(renamed, there);

    if (error != noErr && old != leaf)
    {
        MacFile::pstring(old, name);
        Hfs::rename(renamed, name);
    }

    return code(error == noErr ? FlushVol(nullptr, item.vRefNum) : error);
}

std::string Mac9Disks::remove(const std::string& path)
{
    FSSpec spec;
    FSSpec first;
    CInfoPBRec pb;

    if (isDisk(path))
    {
        return "permission";
    }

    if (const OSErr error = about(path, &pb, &spec); error != noErr)
    {
        return code(error);
    }

    if (MacFolder::isFolder(pb) && MacFolder{ spec.vRefNum, pb.dirInfo.ioDrDirID }.at(1, &first, &pb))
    {
        return "not-empty"; // the system would only say that it is busy
    }

    Hfs::unlock(spec);

    const OSErr error = Hfs::remove(spec);

    return code(error == noErr ? FlushVol(nullptr, spec.vRefNum) : error);
}

void Mac9Disks::date(const std::string& path, std::int64_t changed)
{
    FSSpec spec;
    CInfoPBRec pb;

    if (about(path, &pb, &spec) != noErr || MacFolder::isFolder(pb))
    {
        return;
    }

    pb.hFileInfo.ioFlMdDat = static_cast<unsigned long>(changed / 1000 + k1970 + Mac9Files::secondsFromGmt());
    pb.hFileInfo.ioNamePtr = spec.name;
    pb.hFileInfo.ioDirID = spec.parID; // the call before put the file's number there

    PBSetCatInfoSync(&pb);
}

// Not for what came with a type of its own.
void Mac9Disks::adopt(const std::string& from, const std::string& to)
{
    FSSpec old;
    FSSpec made;
    FInfo its = {};
    FInfo info = {};
    if (MacFile::spec(from, &old) == noErr && MacFile::spec(to, &made) == noErr && Hfs::about(old, &its) == noErr &&
        Hfs::about(made, &info) == noErr && info.fdType == kUnknown && info.fdCreator == MacFile::kCreator)
    {
        info.fdType = its.fdType;
        info.fdCreator = its.fdCreator;
        Hfs::set(made, info);
    }
}

void Mac9Disks::open(const std::string& path)
{
    FSSpec spec;
    FInfo info = {};

    if (MacFile::spec(path, &spec) != noErr || Hfs::about(spec, &info) != noErr || info.fdType != kUnknown ||
        info.fdCreator != MacFile::kCreator)
    {
        return;
    }

    const std::string name = base::Text::lower(MacFile::text(spec.name));

    const auto fits = [&](const TypeOf& one)
    {
        return name.ends_with(one.ending);
    };

    const auto* known = std::find_if(std::begin(kTypes), std::end(kTypes), fits);

    info.fdType = known == std::end(kTypes) ? kUnknown : known->type;
    info.fdCreator = known == std::end(kTypes) ? kUnknown : known->creator;
    Hfs::set(spec, info);
}

std::string Mac9Disks::rights(const std::string& path) const
{
    FSSpec spec;
    CInfoPBRec pb;

    return about(path, &pb, &spec) == noErr && !MacFolder::isFolder(pb) && (pb.hFileInfo.ioFlAttrib & kLockedBit)
               ? "locked"
               : "";
}

std::vector<std::string> Mac9Disks::fixed() const
{
    MacFolder system;

    if (!MacSystem::folder('macs', &system.volume, &system.id))
    {
        return {};
    }

    const std::string path = system.path();
    return
    {
        path, path + ":System", path + ":Finder", path + ":Extensions", path + ":Control Panels", path + ":Preferences"
    };
}

} // namespace updraft::macos9
