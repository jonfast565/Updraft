#include "Huffman.h"

#include "HuffmanTree.h"

namespace updraft::legacy::stuffit
{

bool Huffman::unpack(PackedFork& in, ForkWriter& out)
{
    HuffmanTree tree;

    if (!tree.read(in))
    {
        return false;
    }

    while (out.wants())
    {
        const int c = tree.symbol(in);

        if (c < 0 || !in.ok())
        {
            return false;
        }

        out.put(static_cast<unsigned char>(c));
    }

    return true;
}

} // namespace updraft::legacy::stuffit
