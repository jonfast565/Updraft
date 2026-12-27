#include "HyperV.h"

#include <cstdlib>
#include <string>

std::string HyperV::value(const std::string& name) const
{
    for (const auto& [k, v] : values)
    {
        if (k == name)
        {
            return v;
        }
    }

    return "(none)";
}
