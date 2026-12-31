#include "updraft/stuffit/StuffIt.h"

#include "stuffit/Archive.h"
#include "Unpacker.h"

namespace updraft::legacy
{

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
