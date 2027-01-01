#include "RiscFile.h"

#include "updraft/base/PathBuilder.h"

#include <kernel.h>
#include <swis.h>

namespace updraft::riscos
{

namespace
{

constexpr int kReadNoPath = 17; // of OS_File
constexpr int kSetType = 18;
constexpr int kCreate = 11;
constexpr int kCreateFolder = 8;
constexpr int kDelete = 6;
constexpr int kRename = 25; // of OS_FSControl
constexpr int kCopy = 26;
constexpr int kSetAll = 1; // of OS_File: both addresses and the attributes
constexpr int kLocked = 8;
constexpr std::int64_t k1970 = 220898880000; // hundredths of a second since 1900
constexpr int kCanonical = 37;
constexpr int kRoom = 55;
constexpr int kOldRoom = 49;
constexpr int kListWithTypes = 10; // of OS_GBPB

} // namespace

RiscFile::Kind RiscFile::kind(const std::string& path)
{
    int found = 0;

    if (path.empty() || _swix(OS_File, _INR(0, 1) | _OUT(0), kReadNoPath, path.c_str(), &found) || found == 0)
    {
        return Kind::None;
    }

    return found == 2 ? Kind::Folder : Kind::File; // 3 is a file that a filing system can look into, like an archive
}

// Where a file has a type it has a date; else these are addresses in memory.
std::int64_t RiscFile::moment(unsigned load, unsigned exec)
{
    const std::int64_t at = stamp(load, exec);

    return load >> 20 == 0xfff && at > k1970 ? (at - k1970) * 10 : 0;
}

std::optional<RiscFile::Entry> RiscFile::about(const std::string& path)
{
    int found = 0;
    unsigned load = 0;
    unsigned exec = 0;
    unsigned length = 0;
    unsigned how = 0;

    if (path.empty() ||
        _swix(OS_File, _INR(0, 1) | _OUT(0) | _OUTR(2, 5), kReadNoPath, path.c_str(), &found, &load, &exec, &length,
              &how) ||
        found == 0)
    {
        return std::nullopt;
    }

    Entry out;

    out.folder = found == 2;
    out.size = std::int64_t(length);
    out.changed = stamp(load, exec);
    out.moment = moment(load, exec);
    out.locked = (how & kLocked) != 0;
    out.type = load >> 20 == 0xfff ? int(load >> 8 & 0xfff) : -1;

    return out;
}

bool RiscFile::setMoment(const std::string& path, std::int64_t moment)
{
    int found = 0;
    unsigned load = 0;
    unsigned how = 0;

    if (_swix(OS_File, _INR(0, 1) | _OUT(0) | _OUT(2) | _OUT(5), kReadNoPath, path.c_str(), &found, &load, &how) ||
        found == 0 || load >> 20 != 0xfff)
    {
        return false;
    }

    const std::int64_t at = moment / 10 + k1970;

    return !_swix(OS_File, _INR(0, 3) | _IN(5), kSetAll, path.c_str(), (load & 0xffffff00) | unsigned(at >> 32 & 0xff),
                  unsigned(at), how);
}

bool RiscFile::unlock(const std::string& path)
{
    constexpr int kSetAttributes = 4;
    unsigned how = 0;

    return !_swix(OS_File, _INR(0, 1) | _OUT(5), kReadNoPath, path.c_str(), &how) &&
           !_swix(OS_File, _INR(0, 1) | _IN(5), kSetAttributes, path.c_str(), how & ~unsigned(kLocked));
}

bool RiscFile::make(const std::string& path, int type)
{
    return !_swix(OS_File, _INR(0, 5), kCreate, path.c_str(), type, 0, 0, 0);
}

bool RiscFile::setType(const std::string& path, int type)
{
    return !_swix(OS_File, _INR(0, 2), kSetType, path.c_str(), type);
}

bool RiscFile::makeFolder(const std::string& path)
{
    const Kind there = kind(path);
    if (there != Kind::None)
    {
        return there == Kind::Folder;
    }

    const std::string above = base::PathBuilder::of(base::PathStyle::RiscOs).folderOf(path);
    if (above.empty() || above == path || !makeFolder(above))
    {
        return false;
    }

    return !_swix(OS_File, _INR(0, 1) | _IN(4), kCreateFolder, path.c_str(), 0) && kind(path) == Kind::Folder;
}

bool RiscFile::remove(const std::string& path)
{
    return kind(path) != Kind::None && !_swix(OS_File, _INR(0, 1), kDelete, path.c_str()) && kind(path) == Kind::None;
}

bool RiscFile::rename(const std::string& from, const std::string& to)
{
    return !_swix(OS_FSControl, _INR(0, 2), kRename, from.c_str(), to.c_str());
}

bool RiscFile::copy(const std::string& from, const std::string& to)
{
    constexpr int kOver = 2; // what is there already

    return !_swix(OS_FSControl, _INR(0, 3), kCopy, from.c_str(), to.c_str(), kOver);
}

std::int64_t RiscFile::stamp(unsigned load, unsigned exec)
{
    return std::int64_t(load & 0xff) << 32 | exec;
}

std::optional<std::vector<RiscFile::Entry>> RiscFile::list(const std::string& folder)
{
    struct Head
    {
        unsigned load;
        unsigned exec;
        unsigned length;
        unsigned attributes;
        int type;
        char name[1];
    };

    if (kind(folder) != Kind::Folder)
    {
        return std::nullopt;
    }

    std::vector<Entry> out;

    alignas(4) char block[1024];

    for (int next = 0; next != -1;)
    {
        int count = 1;

        if (_swix(OS_GBPB, _INR(0, 6) | _OUTR(3, 4), kListWithTypes, folder.c_str(), block, count, next,
                  sizeof block - 1, 0, &count, &next))
        {
            return std::nullopt;
        }

        const auto& head = *reinterpret_cast<const Head*>(block);
        if (count > 0)
        {
            out.push_back(
            {
                head.name, head.type == 2, std::int64_t(head.length), stamp(head.load, head.exec),
                moment(head.load, head.exec), (head.attributes & kLocked) != 0
            });
        }
    }

    return out;
}

std::string RiscFile::real(const std::string& path)
{
    char text[1024];

    int left = 0;
    if (path.empty() ||
        _swix(OS_FSControl, _INR(0, 5) | _OUT(5), kCanonical, path.c_str(), text, 0, 0, sizeof text, &left) || left < 1)
    {
        return {};
    }

    return text;
}

RiscFile::Room RiscFile::room(const std::string& path)
{
    unsigned free = 0;
    unsigned freeMore = 0;
    unsigned all = 0;

    unsigned allMore = 0;
    if (!_swix(OS_FSControl, _INR(0, 1) | _OUTR(0, 1) | _OUTR(3, 4), kRoom, path.c_str(), &free, &freeMore, &all,
               &allMore))
    {
        return { std::int64_t(freeMore) << 32 | free, std::int64_t(allMore) << 32 | all };
    }

    if (!_swix(OS_FSControl, _INR(0, 1) | _OUT(0) | _OUT(2), kOldRoom, path.c_str(), &free, &all))
    {
        return { free, all };
    }

    return {};
}

} // namespace updraft::riscos
