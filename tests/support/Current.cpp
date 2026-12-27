#include "Current.h"

#include <cstdlib>

namespace updraft::test
{

std::string& Current::currentName()
{
    static std::string s;
    return s;
}

const char* Current::function()
{
    return currentName().c_str();
}

void Current::set(std::string name)
{
    currentName() = std::move(name);
}

} // namespace updraft::test
