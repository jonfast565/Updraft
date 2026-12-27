#include "updraft/io/HttpClient.h"

#include "updraft/base/Text.h"

namespace updraft::io
{

bool HttpClient::headerNameEquals(std::string_view a, std::string_view b)
{
    return base::Text::lower(a) == base::Text::lower(b);
}

} // namespace updraft::io
