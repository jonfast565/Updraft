#include "updraft/files/Item.h"

#include "updraft/files/Names.h"

namespace updraft::files
{

bool Item::valid() const
{
    return Names::relative(path) && (!folder || size == 0);
}

} // namespace updraft::files
