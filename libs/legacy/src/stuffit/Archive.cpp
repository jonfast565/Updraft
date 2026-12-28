#include "Archive.h"

#include "ClassicArchive.h"
#include "PackedFile.h"
#include "StuffIt5Archive.h"

#include <algorithm>

namespace updraft::legacy::stuffit
{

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

        const bool ends = header.kind == Header::Kind::FolderEnd;

        if (ends && m_folders.empty())
        {
            return fail(ClassicArchive::kDamaged);
        }

        if (ends)
        {
            m_folders.pop_back();
            continue;
        }

        if (!goodName(header.name))
        {
            return fail("The archive holds a name that cannot be used");
        }

        PackedFile file = std::move(header.file);

        for (const Folder& folder : m_folders)
        {
            file.entry.path.push_back(folder.name);
        }

        file.entry.path.push_back(header.name);

        constexpr std::size_t kDeepest = 32;
        const bool isFolder = header.kind == Header::Kind::Folder;

        if (isFolder && m_folders.size() == kDeepest)
        {
            return fail("The archive's folders are too deep");
        }

        if (isFolder)
        {
            m_folders.push_back({ header.name, header.at });
            file.entry.folder = true;
            return file;
        }

        const std::uint64_t end = std::uint64_t(m_at) + file.resource.size + file.data.size;

        if (end > m_size)
        {
            return fail(ClassicArchive::kDamaged);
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
