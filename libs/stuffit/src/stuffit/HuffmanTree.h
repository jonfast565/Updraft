// +--------------------------------------------------------------------------------------------------+
// | File:        HuffmanTree.h                                                                       |
// | Description: The tree comes first, from the top: 0 = two branches follow, 1 = a byte follows.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackedFork.h"
#include "PrefixCode.h"

namespace updraft::legacy::stuffit
{

// The tree comes first, from the top: 0 = two branches follow, 1 = a byte follows.
class HuffmanTree
{
public:
    bool read(PackedFork& in);

    int symbol(PackedFork& in) const
    {
        const auto path = [&in]
        {
            return in.highBit();
        };

        return m_only >= 0 ? m_only : m_code.read(path);
    }

private:
    struct Open
    {
        std::uint32_t code;
        int length;
    };

    static constexpr int kDeepest = 31;
    static constexpr int kMostNodes = 511;

    bool leaf(PackedFork& in, const Open& at);

    PrefixCode m_code;
    int m_only = -1;
    int m_nodes = 0;
};

} // namespace updraft::legacy::stuffit
