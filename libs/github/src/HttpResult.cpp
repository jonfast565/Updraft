#include "HttpResult.h"

#include "updraft/base/Text.h"

namespace updraft
{

std::string HttpResult::header(std::string_view name) const
{
    for (const auto& h : headers)
    {
        if (base::Text::lower(h.name) == base::Text::lower(name))
        {
            return h.value;
        }
    }

    return {};
}

} // namespace updraft
