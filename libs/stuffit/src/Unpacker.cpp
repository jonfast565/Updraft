#include "Unpacker.h"

#include "stuffit/Arsenic.h"
#include "stuffit/Huffman.h"
#include "stuffit/Lzw.h"
#include "stuffit/Method13.h"
#include "stuffit/PackedFile.h"
#include "stuffit/Rle90.h"
#include "stuffit/Stored.h"
#include "updraft/stuffit/StuffIt.h"

#include <map>

namespace updraft::legacy
{

std::string Unpacker::take(Stream& archive, const stuffit::PackedFile& file)
{
    const StuffIt::Entry& entry = file.entry;

    if (++m_entries > m_limits.entries)
    {
        return "The archive holds too many files";
    }

    m_bytes += std::uint64_t(entry.dataSize) + entry.resourceSize;

    if (m_bytes > m_limits.bytes)
    {
        return "The archive is too large";
    }

    std::string why = m_to.begin(entry);

    if (!why.empty() || entry.folder)
    {
        return why;
    }

    why = fork(archive, entry, StuffIt::Fork::Resource, file.resource, entry.resourceSize);

    if (why.empty())
    {
        why = fork(archive, entry, StuffIt::Fork::Data, file.data, entry.dataSize);
    }

    return why.empty() ? m_to.end(entry) : why;
}

Unpacker::Method Unpacker::method(int number)
{
    static const std::map<int, Method> kMethods
    {
        {
            0,
            stuffit::Stored::unpack
        },
        {
            1,
            stuffit::Rle90::unpack
        },
        {
            2,
            stuffit::Lzw::unpack
        },
        {
            3,
            stuffit::Huffman::unpack
        },
        {
            13,
            stuffit::Method13::unpack
        },
        {
            15,
            stuffit::Arsenic::unpack
        }
    };

    const auto it = kMethods.find(number);

    return it == kMethods.end() ? nullptr : it->second;
}

std::string Unpacker::fork(Stream& archive, const StuffIt::Entry& e, StuffIt::Fork which,
                           const stuffit::PackedFile::Fork& packed, std::uint32_t size)
{
    stuffit::PackedFork in(archive, packed.size, m_tick);
    const std::string damaged = "The archive is damaged: " + e.path.back();

    if (size == 0)
    {
        return in.skipRest() ? std::string() : damaged;
    }

    const Method unpack = method(packed.method);

    if (!unpack)
    {
        return "Packed in a way that is not supported (" + std::to_string(packed.method) + "): " + e.path.back();
    }

    const std::unique_ptr<Stream> to = m_to.fork(e, which);
    const std::string unwritten = "Cannot write " + e.path.back() + " (is the disk full?)";

    if (!to)
    {
        return unwritten;
    }

    stuffit::ForkWriter out(to.get(), size, m_tick);
    const bool made = unpack(in, out);
    const bool all = out.finish();

    if (!out.written() || !to->finish())
    {
        return unwritten;
    }

    if (out.starved())
    {
        return "Not enough memory to unpack " + e.path.back();
    }

    // StuffIt keeps no checksum for method 15
    if (!made || !all || (packed.method != kArsenic && out.crc16() != packed.crc) || !in.skipRest())
    {
        return damaged;
    }

    return {};
}

} // namespace updraft::legacy
