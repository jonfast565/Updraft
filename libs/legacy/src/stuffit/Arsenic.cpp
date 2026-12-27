// Method 15: https://github.com/idolpx/munbox/blob/main/docs/internals/sit15.md and
// http://www.russotto.net/arseniccomp.html
#include "Arsenic.h"

#include "Block.h"
#include "BlockReader.h"
#include "Runs.h"
#include "Unsorted.h"

#include <algorithm>
#include <new>

namespace updraft::legacy::stuffit
{

bool Arsenic::unpack(PackedFork& in, ForkWriter& out)
{
    BlockReader blocks(in);

    if (!blocks.start())
    {
        return false;
    }

    Block block;

    const std::uint64_t most = std::uint64_t(out.size()) + out.size() / 4 + 1; // Runs can make four bytes five
    if (!block.reserve(std::uint32_t(std::min<std::uint64_t>(most, blocks.blockSize()))))
    {
        return out.lacksMemory();
    }

    Runs runs;
    while (out.wants())
    {
        if (!blocks.more() || !blocks.next(&block))
        {
            return false;
        }

        for (Unsorted bytes(block); bytes.more() && out.wants();)
        {
            runs.put(bytes.next(), out);
        }
    }

    return true;
}

} // namespace updraft::legacy::stuffit
