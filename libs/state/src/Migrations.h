#pragma once
#include <string>
#include <vector>

namespace updraft::migrations
{

// Index i holds the portable SQL (see db::Sql) that takes the schema from version i to i+1.
const std::vector<std::vector<std::string>>& all();

}
