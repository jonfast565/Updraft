#include "ProgramJson.h"

#include "updraft/base/Json.h"

namespace updraft::uds
{

std::vector<std::string> ProgramJson::strs(const base::Json& v)
{
    std::vector<std::string> list;

    for (const base::Json& x : v.array())
    {
        list.push_back(x.asString());
    }

    return list;
}

base::Json ProgramJson::strArray(const std::vector<std::string>& v)
{
    base::Json array = base::Json::Array{};

    for (const std::string& s : v)
    {
        array.push(s);
    }

    return array;
}

} // namespace updraft::uds
