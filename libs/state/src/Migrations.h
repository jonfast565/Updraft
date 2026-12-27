// +--------------------------------------------------------------------------------------------------+
// | File:        Migrations.h                                                                        |
// | Description: The SQL steps that take the state database from each schema version to the next.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::migrations
{

// Index i holds the portable SQL (see db::Sql) that takes the schema from version i to i+1.
const std::vector<std::vector<std::string>>& all();

}
