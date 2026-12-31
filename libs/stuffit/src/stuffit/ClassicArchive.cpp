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
    std::string text;

    if (!take(kHeader, &text) || ForkWriter::crc16(0, text.data(), kHeader - 2) != number(text, kHeader - 2, 2))
    {
        return kDamaged;
    }

    const unsigned resource = number(text, 0, 1);
    const unsigned data = number(text, 1, 1);
    const unsigned name = number(text, 2, 1);

    if (resource == kFolderEnd || data == kFolderEnd)
    {
        header->kind = Header::Kind::FolderEnd;
        return {};
    }

    if (name > 63)
    {
        return kDamaged;
    }

    header->name = text.substr(3, name);

    StuffIt::Entry& entry = header->file.entry;
    entry.modified = number(text, 80, 4);
    entry.finderFlags = std::uint16_t(number(text, 74, 2));

    if (resource == kFolder || data == kFolder)
    {
        header->kind = Header::Kind::Folder;
        return {};
    }

    entry.type = number(text, 66, 4);
    entry.creator = number(text, 70, 4);
    entry.resourceSize = number(text, 84, 4);
    entry.dataSize = number(text, 88, 4);

    PackedFile& file = header->file;
    file.resource = { 0, number(text, 92, 4), std::uint16_t(number(text, 100, 2)) };
    file.data = { 0, number(text, 96, 4), std::uint16_t(number(text, 102, 2)) };

    return method(resource, &file.resource.method) && method(data, &file.data.method) ? std::string() : kPassword;
}

} // namespace updraft::legacy::stuffit
