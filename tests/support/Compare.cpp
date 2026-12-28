#include "Compare.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace updraft::test
{

bool Compare::fuzzy(double a, double b)
{
    if (a == b)
    {
        return true;
    }

    if (std::isnan(a) && std::isnan(b))
    {
        return true;
    }

    if (a == 0.0 || b == 0.0)
    {
        return std::abs(a - b) <= 1e-12; // qFuzzyIsNull's tolerance for doubles
    }

    return std::abs(a - b) * 1000000000000. <= std::min(std::abs(a), std::abs(b));
}

std::string Compare::stream(const std::function<void(std::ostream&)>& write)
{
    std::ostringstream os;

    write(os);
    return os.str();
}

} // namespace updraft::test
