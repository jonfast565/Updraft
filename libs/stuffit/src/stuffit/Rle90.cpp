#include "Rle90.h"

namespace updraft::legacy::stuffit
{

bool Rle90::unpack(PackedFork& in, ForkWriter& out)
{
    constexpr unsigned kMark = 0x90;
    unsigned char last = 0;
    while (out.wants())
    {
        const unsigned c = in.byte();
        const unsigned count = c == kMark ? in.byte() : 0;

        if (!in.ok())
        {
            return false;
        }

        if (c == kMark && count > 0)
        {
            out.repeat(last, count - 1);
            continue;
        }

        last = static_cast<unsigned char>(c); // the mark itself is written as the mark and 0
        out.put(last);
    }

    return true;
}

} // namespace updraft::legacy::stuffit
