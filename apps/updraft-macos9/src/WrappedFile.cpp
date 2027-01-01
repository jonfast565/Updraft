#include "WrappedFile.h"

#include "updraft/legacy/MacBinary.h"

#include <algorithm>
#include <cstring>

namespace updraft::macos9
{

using legacy::MacBinary;

std::uint64_t WrappedFile::size(const CInfoPBRec& about)
{
    return std::uint64_t(std::int64_t(MacBinary::kHeader) + MacBinary::padded(about.hFileInfo.ioFlLgLen) +
                         MacBinary::padded(about.hFileInfo.ioFlRLgLen));
}

std::unique_ptr<legacy::Stream> WrappedFile::open(const FSSpec& file, const CInfoPBRec& about, std::uint64_t from)
{
    constexpr unsigned short kHasBundle = 0x2000;
    const auto& it = about.hFileInfo;
    auto out = std::make_unique<WrappedFile>();

    MacBinary head;

    head.type = it.ioFlFndrInfo.fdType;
    head.creator = it.ioFlFndrInfo.fdCreator;
    head.hasIcons = (it.ioFlFndrInfo.fdFlags & kHasBundle) != 0;
    head.dataSize = std::uint32_t(it.ioFlLgLen);
    head.resourceSize = std::uint32_t(it.ioFlRLgLen);

    Part(&parts)[kParts] = out->m_parts;

    parts[0].text = head.header(MacFile::text(file.name), std::uint32_t(it.ioFlCrDat), std::uint32_t(it.ioFlMdDat));
    parts[0].size = parts[0].text.size();
    parts[1].size = head.dataSize;
    parts[1].file = MacFile::open(file, MacFile::Fork::Data, false);
    parts[2].size = std::uint64_t(MacBinary::padded(head.dataSize)) - head.dataSize;
    parts[3].size = head.resourceSize;
    parts[3].file = MacFile::open(file, MacFile::Fork::Resource, false);
    parts[4].size = std::uint64_t(MacBinary::padded(head.resourceSize)) - head.resourceSize;

    return parts[1].file && parts[3].file && out->skip(from) ? std::move(out) : nullptr;
}

std::ptrdiff_t WrappedFile::read(char* to, std::size_t max)
{
    while (m_part < kParts && m_parts[m_part].at == m_parts[m_part].size)
    {
        ++m_part;
    }

    if (m_part == kParts)
    {
        return 0;
    }

    Part& part = m_parts[m_part];
    const auto most = std::size_t(std::min<std::uint64_t>(max, part.size - part.at));
    auto n = std::ptrdiff_t(most);

    if (part.file)
    {
        n = part.file->read(to, most);

        if (n <= 0)
        {
            return -1; // it got shorter meanwhile, and the header promised all of it
        }
    }
    else
    {
        std::memset(to, 0, most);

        if (part.at < part.text.size())
        {
            n = std::ptrdiff_t(part.text.copy(to, most, std::size_t(part.at)));
        }
    }

    part.at += std::uint64_t(n);
    return n;
}

bool WrappedFile::skip(std::uint64_t count)
{
    char block[4096];
    while (count > 0)
    {
        const std::ptrdiff_t n = read(block, std::size_t(std::min<std::uint64_t>(count, sizeof block)));

        if (n <= 0)
        {
            return n == 0; // nothing is left
        }

        count -= std::uint64_t(n);
    }

    return true;
}

} // namespace updraft::macos9
