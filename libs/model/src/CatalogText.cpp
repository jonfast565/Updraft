#include "CatalogText.h"

#include "updraft/base/Json.h"

namespace updraft
{

base::Json CatalogText::texts(const std::vector<std::string>& all)
{
    base::Json a = base::Json::Array{};

    for (const std::string& s : all)
    {
        a.push(s);
    }

    return a;
}

} // namespace updraft
