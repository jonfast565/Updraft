// +--------------------------------------------------------------------------------------------------+
// | File:        PrefixCode.h                                                                        |
// | Description: A Huffman code as a tree that is walked bit by bit.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <vector>

namespace updraft::legacy::stuffit
{

// A Huffman code as a tree that is walked bit by bit.
class PrefixCode
{
public:
    PrefixCode()
        : m_nodes(1)
    {}

    // Symbol i takes lengths[i] bits, 0 = it does not occur; shorter codes come first. False when they cannot all fit.
    bool build(const std::int8_t* lengths, int count);
    bool add(std::uint32_t code, int length, int symbol); // the first bit is the highest one of `length`

    template <typename Bit>
    int read(Bit bit) const // -1: no symbol has this code
    {
        int at = 0;

        do
        {
            at = m_nodes[std::size_t(at)].next[bit()];
        } while (at > 0);

        return at < 0 ? -at - 1 : -1;
    }

private:
    struct Node
    {
        std::int32_t next[2] = { 0, 0 };
    }; // another node, or -1 - symbol; 0 = nothing there

    bool addAll(const std::int8_t* lengths, int count, int length, std::uint64_t* code); // the symbols of this length

    std::vector<Node> m_nodes;
};

} // namespace updraft::legacy::stuffit
