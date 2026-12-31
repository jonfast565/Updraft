#include "HuffmanTree.h"

#include "PackedFork.h"

#include <vector>

namespace updraft::legacy::stuffit
{

bool HuffmanTree::read(PackedFork& in)
{
    std::vector<Open> open
    {
        {
            0,
            0
        }
    };

    while (!open.empty())
    {
        const Open at = open.back();

        open.pop_back();

        if (!in.ok() || at.length > kDeepest || ++m_nodes > kMostNodes)
        {
            return false;
        }

        const bool isLeaf = in.highBit();

        if (isLeaf && !leaf(in, at))
        {
            return false;
        }

        if (isLeaf)
        {
            continue;
        }

        open.push_back({ at.code << 1 | 1, at.length + 1 });
        open.push_back({ at.code << 1, at.length + 1 }); // this one is next
    }

    return in.ok();
}

bool HuffmanTree::leaf(PackedFork& in, const Open& at)
{
    int c = 0;

    for (int i = 0; i < 8; ++i)
    {
        c = c << 1 | int(in.highBit());
    }

    if (at.length == 0)
    {
        m_only = c;
        return true;
    } // the same byte all over

    return m_code.add(at.code, at.length, c);
}

} // namespace updraft::legacy::stuffit
