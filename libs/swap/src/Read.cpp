#include "Read.h"

#include "updraft/base/Json.h"

namespace updraft::selfswap
{

std::vector<std::string> Read::strings(const base::Json& v)
{
    std::vector<std::string> out;

    for (const base::Json& x : v.array())
    {
        out.push_back(x.asString());
    }

    return out;
}

base::Json Read::array(const std::vector<std::string>& v)
{
    base::Json a = base::Json::Array{};

    for (const std::string& s : v)
    {
        a.push(s);
    }

    return a;
}

} // namespace updraft::selfswap
