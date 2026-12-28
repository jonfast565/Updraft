#include "Teardowns.h"

#include <cstdlib>
#include <vector>

namespace updraft::test
{

std::vector<std::function<void()>>& Teardowns::teardowns()
{
    static std::vector<std::function<void()>> v;

    return v;
}

void Teardowns::add(std::function<void()> f)
{
    teardowns().push_back(std::move(f));
}

void Teardowns::run()
{
    auto& currentTeardowns = teardowns();
    while (!currentTeardowns.empty())
    {
        // last made, first torn down
        auto moved = std::move(currentTeardowns.back());

        currentTeardowns.pop_back();
        moved();
    }
}

} // namespace updraft::test
