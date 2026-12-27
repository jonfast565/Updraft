#include "CatalogText.h"

#include "updraft/base/Json.h"

namespace updraft
{

base::Json CatalogText::texts(const std::vector<std::string>& all)
{
    base::Json array = base::Json::Array{};

    for (const std::string& s : all)
    {
        array.push(s);
    }

    return array;
}

} // namespace updraft
