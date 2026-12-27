#include "ProgramJson.h"

#include "updraft/base/Json.h"

namespace updraft::uds
{

std::vector<std::string> ProgramJson::strs(const base::Json& v)
{
    std::vector<std::string> l;

    for (const base::Json& x : v.array())
    {
        l.push_back(x.asString());
    }

    return l;
}

base::Json ProgramJson::strArray(const std::vector<std::string>& v)
{
    base::Json a = base::Json::Array{};

    for (const std::string& s : v)
    {
        a.push(s);
    }

    return a;
}

} // namespace updraft::uds
