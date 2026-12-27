#include "Archive.h"

#include "Fork.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy::stuffit
{

namespace
{

constexpr const char* kDamaged = "The archive is damaged";
constexpr const char* kPassword = "The archive has a password";

// StuffIt 1.5 to 4: https://github.com/mietek/theunarchiver/wiki/StuffItFormat
class ClassicArchive : public Archive
{
public:
    static constexpr std::size_t kStart = 22;

    static bool is(std::string_view s)
    {
        static const std::string_view kNames[] =
        {
            "SIT!", "ST46", "ST50", "ST60", "ST65", "STin", "STi2", "STi3", "STi4"
        };

        return s.size() >= kStart && s.substr(10, 4) == "rLau" &&
               std::find(std::begin(kNames), std::end(kNames), s.substr(0, 4)) != std::end(kNames);
    }

    ClassicArchive(Stream& from, std::string_view start)
        : Archive(from, std::uint32_t(start.size()))
    {
        m_size = number(start, 6, 4);
    }

protected:
    std::string read(Header* header) override
    {
        constexpr std::size_t kHeader = 112;
        constexpr unsigned kFolder = 32, kFolderEnd = 33;
        std::string h;

        if (!take(kHeader, &h) || ForkWriter::crc16(0, h.data(), kHeader - 2) != number(h, kHeader - 2, 2))
        {
            return kDamaged;
        }

        const unsigned resource = number(h, 0, 1), data = number(h, 1, 1), name = number(h, 2, 1);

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
};

// StuffIt 5 to 7: https://github.com/mietek/theunarchiver/wiki/StuffIt5Format
class StuffIt5Archive : public Archive
{
public:
    static constexpr std::size_t kStart = 98;

    static bool is(std::string_view s)
    {
        return s.size() >= kStart && s.substr(0, 16) == "StuffIt (c)1997-" && s.substr(20, 16) == " Aladdin Systems";
    }

    StuffIt5Archive(Stream& from, std::string_view start)
        : Archive(from, std::uint32_t(start.size())),
          m_next(number(start, 88, 4))
    {
        m_size = number(start, 84, 4);
    }

protected:
    std::string read(Header* header) override
    {
        constexpr std::size_t kFixed = 48;
        std::string h;
        header->at = m_next > at() ? m_next : at();

        if ((m_next != 0 && m_next < at()) || !skipTo(header->at) || !take(kFixed, &h) || number(h, 0, 4) != 0xa5a5a5a5)
        {
            return kDamaged;
        }

        m_version = int(number(h, 4, 1));
        const std::size_t size = number(h, 6, 2), secret = number(h, 47, 1), name = number(h, 30, 2);

        if (size < kFixed || !take(size - kFixed, &h) || !whole(h))
        {
            return kDamaged;
        }

        const unsigned flags = number(h, 9, 1);
        const bool folder = flags & 0x40;

        if (flags & 0x20)
        {
            return kPassword;
        }

        header->parent = number(h, 26, 4);

        if (header->parent != this->folder())
        {
            return kDamaged;
        }

        if (folder && number(h, 34, 4) == 0xffffffff)
        {
            header->kind = Header::Kind::FolderEnd;
            m_next = 0;
            return {};
        }

        const std::size_t before = folder ? kFixed : kFixed + secret; // a folder counts its files in that place

        if (before + name > size)
        {
            return kDamaged;
        }

        header->name = h.substr(before, name);
        header->file.entry.modified = number(h, 14, 4);
        m_next = number(h, folder ? 34 : 22, 4); // a folder says where its first item is, a file where the next one is

        if (folder)
        {
            header->kind = Header::Kind::Folder;
            return {};
        }

        return file(h, &header->file);
    }

private:
    static bool whole(std::string h)
    {
        const std::uint32_t crc = number(h, 32, 2);
        h[32] = h[33] = 0;
        return ForkWriter::crc16(0, h.data(), h.size()) == crc;
    }

    std::string file(const std::string& h, PackedFile* f)
    {
        std::string more;
        const std::size_t size = m_version == 1 ? 36 : 32;

        if (!take(size, &more))
        {
            return kDamaged;
        }

        StuffIt::Entry& e = f->entry;
        e.type = number(more, 4, 4);
        e.creator = number(more, 8, 4);
        e.finderFlags = std::uint16_t(number(more, 12, 2));
        e.dataSize = number(h, 34, 4);
        f->data = { 0, number(h, 38, 4), std::uint16_t(number(h, 42, 2)) };

        if (!method(number(h, 46, 1), &f->data.method))
        {
            return kPassword;
        }

        if (!(number(more, 0, 2) & 1))
        {
            return {}; // no resource fork
        }

        if (!take(14, &more))
        {
            return kDamaged;
        }

        e.resourceSize = number(more, size, 4);
        f->resource = { 0, number(more, size + 4, 4), std::uint16_t(number(more, size + 8, 2)) };
        return method(number(more, size + 12, 1), &f->resource.method) ? std::string() : kPassword;
    }

    std::uint32_t m_next; // where the next header is, 0 = right here
    int m_version = 1;
};

} // namespace

std::unique_ptr<Archive> Archive::open(Stream& from, std::string* why)
{
    std::string start(ClassicArchive::kStart, '\0');
    std::size_t have = 0;
    const auto fill = [&](std::size_t size)
    {
        start.resize(size);

        for (std::ptrdiff_t n = 1; have < size && n > 0; have += std::size_t(std::max<std::ptrdiff_t>(n, 0)))
        {
            n = from.read(start.data() + have, size - have);
        }

        return have == size;
    };

    if (fill(ClassicArchive::kStart) && ClassicArchive::is(start))
    {
        return std::make_unique<ClassicArchive>(from, start);
    }

    if (start.substr(0, 8) == "StuffIt!")
    {
        *why = "StuffIt X archives (.sitx) are not supported";
        return nullptr;
    }

    if (have == ClassicArchive::kStart && fill(StuffIt5Archive::kStart) && StuffIt5Archive::is(start))
    {
        return std::make_unique<StuffIt5Archive>(from, start);
    }

    *why = "Not a StuffIt archive";
    return nullptr;
}

std::optional<PackedFile> Archive::next(std::string* why)
{
    const auto fail = [why](const char* what)
    {
        *why = what;
        return std::nullopt;
    };

    for (;;)
    {
        if (m_at == m_size && m_folders.empty())
        {
            return std::nullopt; // the end
        }

        Header header;

        *why = read(&header);
        if (!why->empty())
        {
            return std::nullopt;
        }

        if (header.kind == Header::Kind::FolderEnd)
        {
            if (m_folders.empty())
            {
                return fail(kDamaged);
            }

            m_folders.pop_back();
            continue;
        }

        if (!goodName(header.name))
        {
            return fail("The archive holds a name that cannot be used");
        }

        PackedFile file = std::move(header.file);

        for (const Folder& f : m_folders)
        {
            file.entry.path.push_back(f.name);
        }

        file.entry.path.push_back(header.name);

        if (header.kind == Header::Kind::Folder)
        {
            constexpr std::size_t kDeepest = 32;
            if (m_folders.size() == kDeepest)
            {
                return fail("The archive's folders are too deep");
            }

            m_folders.push_back({ header.name, header.at });
            file.entry.folder = true;
            return file;
        }

        const std::uint64_t end = std::uint64_t(m_at) + file.resource.size + file.data.size;

        if (end > m_size)
        {
            return fail(kDamaged);
        }

        m_at = std::uint32_t(end);
        return file;
    }
}

bool Archive::take(std::size_t count, std::string* bytes)
{
    if (m_at > m_size || count > m_size - m_at)
    {
        return false;
    }

    const std::size_t before = bytes->size();
    bytes->resize(before + count);

    for (std::size_t have = 0; have < count;)
    {
        const std::ptrdiff_t n = m_from.read(bytes->data() + before + have, count - have);

        if (n <= 0)
        {
            return false;
        }

        have += std::size_t(n);
    }

    m_at += std::uint32_t(count);
    return true;
}

bool Archive::skipTo(std::uint32_t at)
{
    std::string passed;
    for (; m_at < at; passed.clear())
    {
        if (!take(std::min<std::size_t>(at - m_at, 4096), &passed))
        {
            return false;
        }
    }

    return m_at == at;
}

std::uint32_t Archive::number(std::string_view s, std::size_t at, int bytes)
{
    std::uint32_t v = 0;

    for (int i = 0; i < bytes; ++i)
    {
        v = v << 8 | static_cast<unsigned char>(s[at + std::size_t(i)]);
    }

    return v;
}

bool Archive::method(unsigned raw, int* method)
{
    *method = int(raw & 15);
    return !(raw & 0x10);
}

// A Mac name; only the invisible file with a folder's icon has a control character in it. No separator, no way up.
bool Archive::goodName(std::string_view name)
{
    if (name == "Icon\r")
    {
        return true;
    }

    const auto bad = [](char c)
    {
        return static_cast<unsigned char>(c) < 32 || c == 127 || c == ':';
    };

    return !name.empty() && name.size() <= 63 && name != "." && name != ".." &&
           std::none_of(name.begin(), name.end(), bad);
}

} // namespace updraft::legacy::stuffit
