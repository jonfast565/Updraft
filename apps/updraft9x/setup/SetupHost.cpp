#include "SetupHost.h"

#include <cstdio>
#include <io.h>

namespace updraft::win9x
{

bool SetupHost::commit(std::FILE* file)
{
    return _commit(_fileno(file)) == 0;
}

} // namespace updraft::win9x
