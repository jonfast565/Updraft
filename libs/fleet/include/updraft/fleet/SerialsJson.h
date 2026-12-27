// +--------------------------------------------------------------------------------------------------+
// | File:        SerialsJson.h                                                                       |
// | Description: How a machine keeps them, and tells them to its server: {"alex": 1767225600}        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <map>

namespace updraft::fleet
{

// The highest serial used, for each account by its id.
using Serials = std::map<std::string, std::int64_t>;

// How a machine keeps them, and tells them to its server: {"alex": 1767225600}
class UPDRAFT_FLEET_EXPORT SerialsJson
{
public:
    static base::Json of(const Serials& serials);
    static std::optional<Serials> read(const base::Json& o); // nullopt: damaged, so nothing may be let in
};

} // namespace updraft::fleet
