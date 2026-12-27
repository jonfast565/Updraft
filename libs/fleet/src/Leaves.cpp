#include "Leaves.h"

#include "updraft/base/Json.h"

namespace updraft::fleet
{

void Leaves::walk(const base::Json& v, const std::string& path, const Visit& visit)
{
    if (v.isObject() && v.size() > 0)
    {
        for (const auto& [key, member] : v.object())
        {
            walk(member, path.empty() ? key : path + "." + key, visit);
        }

        return;
    }

    if (v.isArray() && v.size() > 0)
    {
        for (std::size_t i = 0; i < v.size(); ++i)
        {
            walk(v[i], path + "[" + std::to_string(i) + "]", visit);
        }

        return;
    }

    visit(path, v);
}

} // namespace updraft::fleet
