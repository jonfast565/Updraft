#include "updraft/github/Release.h"

namespace updraft
{

const ReleaseAsset* Release::asset(std::string_view n) const
{
    for (const auto& a : assets)
    {
        if (a.name == n)
        {
            return &a;
        }
    }

    return nullptr;
}

} // namespace updraft
