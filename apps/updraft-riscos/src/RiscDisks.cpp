#include "RiscDisks.h"

#include "DiscFile.h"
#include "RiscComputer.h"
#include "RiscFile.h"
#include "RiscHost.h"
#include "updraft/base/PathBuilder.h"
#include "updraft/legacy/RiscOsFileType.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <string_view>
#include <unistd.h>

namespace updraft::riscos
{

using legacy::RiscOsFileType;
using Kind = files::Entry::Kind;

bool RiscDisks::plain(const std::string& path)
{
    constexpr std::string_view kDisc = "<>*\\^|\"";
    constexpr std::string_view kName = "$&%@\\^:*#\"|<>";
    const std::size_t disc = path.find("::");
    const std::size_t root = path.find(".$");

    const auto control = [](char c)
    {
        return static_cast<unsigned char>(c) <= ' ' || c == 0x7f;
    };

    if (disc == std::string::npos || disc == 0 || root == std::string::npos || root < disc + 3 ||
        path.find_first_of(kDisc) < root || std::ranges::any_of(path, control))
    {
        return false;
    }

    const std::string_view rest = std::string_view(path).substr(root + 2);

    return rest.empty() || (rest.front() == '.' && rest.back() != '.' && rest.find("..") == std::string_view::npos &&
                            rest.find_first_of(kName) == std::string_view::npos);
}

std::string RiscDisks::top(const std::string& path)
{
    return path.substr(0, path.find(".$") + 2);
}

std::string RiscDisks::leaf(const std::string& path)
{
    return path.substr(path.rfind('.') + 1);
}

std::string RiscDisks::code()
{
    switch (errno)
    {
    case ENOENT:
        return "gone";
    case EACCES:
    case EPERM:
    case EROFS:
        return "permission";
    case ENOSPC:
        return "full";
    case EBUSY:
        return "in-use";
    default:
        return "failed";
    }
}

// The one it started from, this client's, and the hard discs. An empty drive isn't asked: the system would ask people
// for a disc.
std::vector<legacy::DiskCalls::Thing> RiscDisks::disks() const
{
    std::vector<Thing> out;
    std::vector<std::string> tops = { RiscComputer::home(), top(RiscHost::programFolder()) };

    for (const char* system : { "SDFS", "SCSI", "ADFS" })
    {
        for (int drive = 4; drive < 8; ++drive)
        {
            tops.push_back(RiscFile::real(std::string(system) + "::" + std::to_string(drive) + ".$"));
        }
    }

    for (const std::string& path : tops)
    {
        const auto known = [&](const Thing& one)
        {
            return one.name == path;
        };

        const RiscFile::Room room = plain(path) ? RiscFile::room(path) : RiscFile::Room();

        if (room.all <= 0 || std::ranges::any_of(out, known))
        {
            continue;
        }

        Thing disc;
        disc.name = path;
        disc.kind = Kind::Volume;
        disc.size = std::uint64_t(room.all);

        out.push_back(std::move(disc));
    }

    return out;
}

std::string RiscDisks::walk(const std::string& folder, const Each& each) const
{
    const auto entries = plain(folder) ? RiscFile::list(folder) : std::nullopt;

    if (!entries)
    {
        return RiscFile::kind(folder) == RiscFile::Kind::File ? "not-folder" : "gone";
    }

    for (const RiscFile::Entry& e : *entries)
    {
        Thing thing;
        thing.name = e.name;
        thing.kind = e.folder ? Kind::Folder : Kind::File;
        thing.size = e.folder ? 0 : std::uint64_t(e.size);
        thing.changed = e.moment;

        if (!each(thing))
        {
            break;
        }
    }

    return {};
}

std::string RiscDisks::look(const std::string& path, Thing* out) const
{
    const auto it = plain(path) ? RiscFile::about(path) : std::nullopt;

    if (!it)
    {
        return "gone";
    }

    *out = {};
    out->name = leaf(path);
    out->kind = path == top(path) ? Kind::Volume : it->folder ? Kind::Folder : Kind::File;
    out->size = it->folder ? 0 : std::uint64_t(it->size);
    out->changed = it->moment;

    return {};
}

std::unique_ptr<legacy::Stream> RiscDisks::read(const std::string& path, std::uint64_t from, std::string* why) const
{
    errno = 0;

    std::FILE* const file = plain(path) ? std::fopen(path.c_str(), "rb") : nullptr;

    if (!file || from > INT32_MAX || std::fseek(file, long(from), SEEK_SET) != 0)
    {
        *why = plain(path) ? code() : "gone";

        if (file)
        {
            std::fclose(file);
        }

        return nullptr;
    }

    return std::make_unique<DiscFile>(file);
}

std::unique_ptr<legacy::Stream> RiscDisks::append(const std::string& path, std::string* why)
{
    errno = 0;

    const bool there =
        plain(path) && (RiscFile::kind(path) == RiscFile::Kind::File || RiscFile::make(path, RiscOsFileType::kData));
    std::FILE* const file = there ? std::fopen(path.c_str(), "ab") : nullptr;

    if (!file)
    {
        *why = plain(path) ? code() : "gone";

        return nullptr;
    }

    return std::make_unique<DiscFile>(file);
}

std::string RiscDisks::makeFolder(const std::string& path)
{
    return !plain(path) ? "name" : RiscFile::makeFolder(path) ? "" : "failed";
}

std::string RiscDisks::rename(const std::string& from, const std::string& to)
{
    if (!plain(from) || !plain(to))
    {
        return "name";
    }

    if (top(from) != top(to))
    {
        return "volume";
    }

    return RiscFile::rename(from, to) ? "" : "failed";
}

std::string RiscDisks::remove(const std::string& path)
{
    const RiscFile::Kind kind = plain(path) ? RiscFile::kind(path) : RiscFile::Kind::None;

    if (kind == RiscFile::Kind::None)
    {
        return "gone";
    }

    if (kind == RiscFile::Kind::Folder)
    {
        const auto inside = RiscFile::list(path);
        if (inside && !inside->empty())
        {
            return "not-empty";
        }
    }

    RiscFile::unlock(path);
    return RiscFile::remove(path) ? "" : "in-use";
}

std::int64_t RiscDisks::freeBytes(const std::string& path) const
{
    return plain(path) ? RiscFile::room(top(path)).free : -1;
}

void RiscDisks::date(const std::string& path, std::int64_t changed)
{
    RiscFile::setMoment(path, changed);
}

void RiscDisks::adopt(const std::string& from, const std::string& to)
{
    const auto it = RiscFile::about(from);
    if (it && it->type >= 0)
    {
        RiscFile::setType(to, it->type);
    }
}

void RiscDisks::open(const std::string& path)
{
    RiscFile::setType(path, RiscOsFileType::of(base::PathBuilder::of(base::PathStyle::RiscOs).nameOf(path)));
}

std::string RiscDisks::rights(const std::string& path) const
{
    const auto it = plain(path) ? RiscFile::about(path) : std::nullopt;

    return it && it->locked ? "locked" : "";
}

std::vector<std::string> RiscDisks::fixed() const
{
    const std::string& home = RiscComputer::home();
    return
    {
        home + ".!Boot", home + ".!Boot.Choices", home + ".!Boot.Resources", home + ".!Boot.Utils", home + ".Apps"
    };
}

} // namespace updraft::riscos
