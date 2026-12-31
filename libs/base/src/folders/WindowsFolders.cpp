#include "WindowsFolders.h"

#include "updraft/base/Text.h"

#include <string>

namespace updraft::base
{

std::string WindowsFolders::systemState() const
{
    return Text::replaceAll(variable("ProgramData", "C:/ProgramData"), "\\", "/") + "/" + kProgram;
}

std::string WindowsFolders::userData() const
{
    return Text::replaceAll(variable("LOCALAPPDATA"), "\\", "/");
}

} // namespace updraft::base
