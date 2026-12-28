#include "StuffIt5Archive.h"

#include "ClassicArchive.h"
#include "PackedFile.h"

namespace updraft::legacy::stuffit
{

std::string StuffIt5Archive::read(Header* header)
{
    constexpr std::size_t kFixed = 48;
    std::string text;

    header->at = m_next > at() ? m_next : at();

    if ((m_next != 0 && m_next < at()) || !skipTo(header->at) || !take(kFixed, &text) ||
        number(text, 0, 4) != 0xa5a5a5a5)
    {
        return ClassicArchive::kDamaged;
    }

    m_version = int(number(text, 4, 1));

    const std::size_t size = number(text, 6, 2);
    const std::size_t secret = number(text, 47, 1);
    const std::size_t name = number(text, 30, 2);

    if (size < kFixed || !take(size - kFixed, &text) || !whole(text))
    {
        return ClassicArchive::kDamaged;
    }

    const unsigned flags = number(text, 9, 1);
    const bool folder = flags & 0x40;

    if (flags & 0x20)
    {
        return ClassicArchive::kPassword;
    }

    header->parent = number(text, 26, 4);

    if (header->parent != this->folder())
    {
        return ClassicArchive::kDamaged;
    }

    if (folder && number(text, 34, 4) == 0xffffffff)
    {
        header->kind = Header::Kind::FolderEnd;
        m_next = 0;
        return {};
    }

    const std::size_t before = folder ? kFixed : kFixed + secret; // a folder counts its files in that place

    if (before + name > size)
    {
        return ClassicArchive::kDamaged;
    }

    header->name = text.substr(before, name);
    header->file.entry.modified = number(text, 14, 4);
    m_next = number(text, folder ? 34 : 22, 4); // a folder says where its first item is, a file where the next one is

    if (folder)
    {
        header->kind = Header::Kind::Folder;
        return {};
    }

    return file(text, &header->file);
}

std::string StuffIt5Archive::file(const std::string& h, PackedFile* f)
{
    std::string more;
    const std::size_t size = m_version == 1 ? 36 : 32;

    if (!take(size, &more))
    {
        return ClassicArchive::kDamaged;
    }

    StuffIt::Entry& entry = f->entry;
    entry.type = number(more, 4, 4);
    entry.creator = number(more, 8, 4);
    entry.finderFlags = std::uint16_t(number(more, 12, 2));
    entry.dataSize = number(h, 34, 4);

    f->data = { 0, number(h, 38, 4), std::uint16_t(number(h, 42, 2)) };

    if (!method(number(h, 46, 1), &f->data.method))
    {
        return ClassicArchive::kPassword;
    }

    if (!(number(more, 0, 2) & 1))
    {
        return {}; // no resource fork
    }

    if (!take(14, &more))
    {
        return ClassicArchive::kDamaged;
    }

    entry.resourceSize = number(more, size, 4);
    f->resource = { 0, number(more, size + 4, 4), std::uint16_t(number(more, size + 8, 2)) };
    return method(number(more, size + 12, 1), &f->resource.method) ? std::string() : ClassicArchive::kPassword;
}

} // namespace updraft::legacy::stuffit
