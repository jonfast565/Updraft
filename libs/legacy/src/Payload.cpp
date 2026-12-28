#include "updraft/legacy/Payload.h"

#include <algorithm>

namespace updraft::legacy
{

const Payload::Item* Payload::pick(const std::vector<Item>& items, std::string* why)
{
    static constexpr struct
    {
        Kind kind;
        const char* many;
    } kOrder[] =
    {
        { Kind::Package, "It holds more than one package" },
        { Kind::Application, "It holds more than one application" },
        { Kind::Folder, "It holds more than one folder with an application" }
    };

    for (const auto& look : kOrder)
    {
        const auto is = [&look](const Item& i)
        {
            return i.kind == look.kind;
        };

        const auto count = std::count_if(items.begin(), items.end(), is);

        if (count == 1)
        {
            return &*std::find_if(items.begin(), items.end(), is);
        }

        if (count > 1)
        {
            *why = look.many;

            return nullptr;
        }
    }

    *why = "It holds no application";

    return nullptr;
}

} // namespace updraft::legacy
