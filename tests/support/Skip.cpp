#include "Skip.h"

#include <cstdlib>

namespace updraft::test
{

std::string& Skip::skipReason()
{
    static std::string text;

    return text;
}

bool& Skip::skipMarked()
{
    static bool b = false;

    return b;
}

void Skip::mark(std::string why)
{
    skipReason() = std::move(why);
    skipMarked() = true;
}

bool Skip::take(std::string* why)
{
    if (!skipMarked())
    {
        return false;
    }

    if (why)
    {
        *why = skipReason();
    }

    skipMarked() = false;
    return true;
}

} // namespace updraft::test
