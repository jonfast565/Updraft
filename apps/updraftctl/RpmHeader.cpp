#include "RpmHeader.h"

#include "RpmType.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"

#include <algorithm>

namespace updraft::nativepkg
{

void RpmHeader::strings(int tag, const std::vector<std::string>& v)
{
    std::string text;

    for (const std::string& s : v)
    {
        text += s + '\0';
    }

    put(tag, kStringArray, int(v.size()), text);
}

void RpmHeader::int32(int tag, const std::vector<std::uint32_t>& v)
{
    std::string text;

    for (const std::uint32_t x : v)
    {
        be32(text, x);
    }

    put(tag, kInt32, int(v.size()), text);
}

void RpmHeader::int16(int tag, const std::vector<std::uint16_t>& v)
{
    std::string text;

    for (const std::uint16_t x : v)
    {
        be16(text, x);
    }

    put(tag, kInt16, int(v.size()), text);
}

std::string RpmHeader::build(int regionTag) const
{
    std::vector<Entry> sorted = m_entries;

    const auto byTag = [](const Entry& a, const Entry& b)
    {
        return a.tag < b.tag;
    };

    std::ranges::stable_sort(sorted, byTag);

    std::string store;
    std::string index;

    for (const Entry& e : sorted)
    {
        const std::size_t align = e.type == kInt16 ? 2 : e.type == kInt32 ? 4 : 1;
        while (store.size() % align)
        {
            store += '\0';
        }

        be32(index, std::uint32_t(e.tag));
        be32(index, std::uint32_t(e.type));
        be32(index, std::uint32_t(store.size()));
        be32(index, std::uint32_t(e.count));
        store += e.data;
    }

    const int nindex = int(sorted.size()) + 1; // including the region entry
    std::string region;

    be32(region, std::uint32_t(regionTag));
    be32(region, kBin);
    be32(region, std::uint32_t(-(nindex * 16)));
    be32(region, 16);

    std::string regionIndex;

    be32(regionIndex, std::uint32_t(regionTag));
    be32(regionIndex, kBin);
    be32(regionIndex, std::uint32_t(store.size()));
    be32(regionIndex, 16);
    store += region;

    std::string text("\x8e\xad\xe8\x01", 4);
    text += std::string(4, '\0');

    be32(text, std::uint32_t(nindex));
    be32(text, std::uint32_t(store.size()));
    return text + regionIndex + index + store;
}

} // namespace updraft::nativepkg

namespace
{

using namespace updraft;

}
