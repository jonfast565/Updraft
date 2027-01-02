#include "updraft/model/BootMark.h"

namespace updraft
{

bool BootMark::another(const BootMark& then, const BootMark& now)
{
    if (!then.id.empty() && !now.id.empty())
    {
        return then.id != now.id;
    }

    return now.uptimeMs < then.uptimeMs;
}

} // namespace updraft
