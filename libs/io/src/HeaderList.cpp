#include "HeaderList.h"

#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpHeader.h"

namespace updraft::io
{

std::string HeaderList::find(const std::vector<HttpHeader>& headers, std::string_view name)
{
    for (const HttpHeader& h : headers)
    {
        if (HttpClient::headerNameEquals(h.name, name))
        {
            return h.value;
        }
    }

    return {};
}

} // namespace updraft::io
