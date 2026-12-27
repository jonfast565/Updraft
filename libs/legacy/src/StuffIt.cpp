#include "updraft/legacy/StuffIt.h"

#include "stuffit/Archive.h"
#include "stuffit/Methods.h"

#include <algorithm>
#include <map>

namespace updraft::legacy
{

namespace
{

using stuffit::ForkWriter;
using stuffit::PackedFork;
using stuffit::PackedFile;

class Unpacker
{
public:
    Unpacker(StuffIt::Sink& to, const StuffIt::Limits& limits, const PackedFork::Tick& tick)
        : m_to(to),
          m_limits(limits),
          m_tick(tick)
    {}

    std::string take(Stream& archive, const PackedFile& file)
    {
        const StuffIt::Entry& e = file.entry;

        if (++m_entries > m_limits.entries)
        {
            return "The archive holds too many files";
        }

        m_bytes += std::uint64_t(e.dataSize) + e.resourceSize;

        if (m_bytes > m_limits.bytes)
        {
            return "The archive is too large";
        }

        std::string why = m_to.begin(e);

        if (!why.empty() || e.folder)
        {
            return why;
        }

        why = fork(archive, e, StuffIt::Fork::Resource, file.resource, e.resourceSize);

        if (why.empty())
        {
            why = fork(archive, e, StuffIt::Fork::Data, file.data, e.dataSize);
        }

        return why.empty() ? m_to.end(e) : why;
    }

private:
    using Method = bool (*)(PackedFork&, ForkWriter&);

    static Method method(int number)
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

    std::string fork(Stream& archive, const StuffIt::Entry& e, StuffIt::Fork which, const PackedFile::Fork& packed,
                     std::uint32_t size)
    {
        PackedFork in(archive, packed.size, m_tick);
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

        ForkWriter out(to.get(), size, m_tick);
        const bool made = unpack(in, out), all = out.finish();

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

    static constexpr int kArsenic = 15;
    StuffIt::Sink& m_to;
    const StuffIt::Limits& m_limits;
    const PackedFork::Tick& m_tick;
    int m_entries = 0;
    std::uint64_t m_bytes = 0;
};

} // namespace

std::string StuffIt::unpack(Stream& archive, Sink& to, const Limits& limits, const std::function<void()>& tick)
{
    std::string why;
    const std::unique_ptr<stuffit::Archive> reader = stuffit::Archive::open(archive, &why);

    if (!reader)
    {
        return why;
    }

    Unpacker unpacker(to, limits, tick);
    while (const auto file = reader->next(&why))
    {
        why = unpacker.take(archive, *file);

        if (!why.empty())
        {
            return why;
        }
    }

    return why;
}

} // namespace updraft::legacy
