#include "updraft/legacy/Registry.h"

#include "updraft/base/RegistryKey.h"
#include "updraft/base/Text.h"

namespace updraft::legacy
{

using base::Text;

std::string Registry::key(std::string_view hive, std::string_view path)
{
    return base::RegistryKey::normal(hive, path);
}

} // namespace updraft::legacy
