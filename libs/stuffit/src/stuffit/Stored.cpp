#include "Stored.h"

namespace updraft::legacy::stuffit
{

bool Stored::unpack(PackedFork& in, ForkWriter& out)
{
    while (out.wants() && in.ok())
    {
        const unsigned c = in.byte();
        if (in.ok())
        {
            out.put(static_cast<unsigned char>(c));
        }
    }

    return in.ok();
}

} // namespace updraft::legacy::stuffit
