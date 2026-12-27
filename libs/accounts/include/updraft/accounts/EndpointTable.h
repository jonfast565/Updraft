// +--------------------------------------------------------------------------------------------------+
// | File:        EndpointTable.h                                                                     |
// | Description: The one list of the admin API's endpoints and who may call each.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Endpoint.h"
#include "updraft/accounts/Export.h"

#include <string_view>
#include <vector>

namespace updraft::accounts
{

// The one list of the admin API's endpoints and who may call each. FleetServer asks it before any handler runs and
// refuses what is not listed, so a new endpoint without a row cannot be reached.
class UPDRAFT_ACCOUNTS_EXPORT EndpointTable
{
public:
    struct Match
    {
        const Endpoint* endpoint = nullptr; // null: refused
        bool pathKnown = false;             // the path exists, for another method
    };

    static const std::vector<Endpoint>& all();
    static Match find(std::string_view method, std::string_view path);
    static bool matches(std::string_view pattern, std::string_view path);
};

} // namespace updraft::accounts
