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
    auto& v = teardowns();
    while (!v.empty())
    {
        // last made, first torn down
        auto f = std::move(v.back());
        v.pop_back();
        f();
    }
}

} // namespace updraft::test
