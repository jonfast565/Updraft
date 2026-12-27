#include "ClassicArchive.h"

#include "ForkWriter.h"
#include "PackedFile.h"

#include <algorithm>

namespace updraft::legacy::stuffit
{

bool ClassicArchive::is(std::string_view s)
{
    static const std::string_view kNames[] = { "SIT!", "ST46", "ST50", "ST60", "ST65", "STin", "STi2", "STi3", "STi4" };

    return s.size() >= kStart && s.substr(10, 4) == "rLau" &&
           std::find(std::begin(kNames), std::end(kNames), s.substr(0, 4)) != std::end(kNames);
}

std::string ClassicArchive::read(Header* header)
{
    constexpr std::size_t kHeader = 112;
    constexpr unsigned kFolder = 32;
    constexpr unsigned kFolderEnd = 33;
    std::string h;

    if (!take(kHeader, &h) || ForkWriter::crc16(0, h.data(), kHeader - 2) != number(h, kHeader - 2, 2))
    {
        return kDamaged;
    }

    const unsigned resource = number(h, 0, 1);
    const unsigned data = number(h, 1, 1);
    const unsigned name = number(h, 2, 1);

    if (resource == kFolderEnd || data == kFolderEnd)
    {
        header->kind = Header::Kind::FolderEnd;
        return {};
    }

    if (name > 63)
    {
        return kDamaged;
    }

    header->name = h.substr(3, name);
    StuffIt::Entry& e = header->file.entry;
    e.modified = number(h, 80, 4);
    e.finderFlags = std::uint16_t(number(h, 74, 2));

    if (resource == kFolder || data == kFolder)
    {
        header->kind = Header::Kind::Folder;
        return {};
    }

    e.type = number(h, 66, 4);
    e.creator = number(h, 70, 4);
    e.resourceSize = number(h, 84, 4);
    e.dataSize = number(h, 88, 4);
    PackedFile& f = header->file;
    f.resource = { 0, number(h, 92, 4), std::uint16_t(number(h, 100, 2)) };
    f.data = { 0, number(h, 96, 4), std::uint16_t(number(h, 102, 2)) };
    return method(resource, &f.resource.method) && method(data, &f.data.method) ? std::string() : kPassword;
}

} // namespace updraft::legacy::stuffit
