// +--------------------------------------------------------------------------------------------------+
// | File:        Sources.h                                                                           |
// | Description: The server's answers a report is made from; anything missing is simply not known.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rollout/Plan.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::results
{

// The server's answers a report is made from; anything missing is simply not known.
struct Sources
{
    std::vector<std::pair<std::string, base::Json>> commands; // id, GET /admin/commands/<id>/machines (null: not there)
    base::Json list;                            // the array of GET /admin/commands (older servers say less above)
    base::Json machines;                        // the array of GET /admin/machines
    std::map<std::string, base::Json> installs; // id of an install, GET /admin/rollout?product=&version=
    std::optional<rollout::Plan> plan;          // a staged rollout as a whole...
    base::Json rollout;                         // ...and GET rollout::Evidence::path
};

} // namespace updraft::results
