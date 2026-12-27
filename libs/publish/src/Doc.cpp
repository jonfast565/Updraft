#include "Doc.h"

#include "updraft/base/Json.h"

namespace updraft::publish
{

bool Doc::has(const base::Json& array, const std::string& v)
{
    for (const base::Json& e : array.array())
    {
        if (e.isString() && e.asString() == v)
        {
            return true;
        }
    }

    return false;
}

void Doc::put(Obj& o, std::string_view key, Obj value)
{
    if (value.empty())
    {
        o.erase(key);
    }
    else
    {
        o[key] = base::Json(std::move(value));
    }
}

} // namespace updraft::publish
