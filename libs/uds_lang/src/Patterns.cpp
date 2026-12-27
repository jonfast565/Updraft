#include "Patterns.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Regex.h"
#include "updraft/base/Sha256.h"

#include <cstdlib>
#include <map>

namespace updraft::uds
{

const base::Regex& Patterns::get(const char* pattern)
{
    static std::map<std::string, base::Regex> cache;
    auto it = cache.find(pattern);

    if (it == cache.end())
    {
        it = cache.emplace(pattern, *base::Regex::compile(pattern)).first;
    }

    return it->second;
}

} // namespace updraft::uds
