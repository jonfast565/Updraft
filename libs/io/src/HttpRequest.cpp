#include "updraft/io/HttpRequest.h"

#include "HeaderList.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpHeader.h"

namespace updraft::io
{

std::string HttpRequest::header(std::string_view name) const
{
    return HeaderList::find(headers, name);
}

void HttpRequest::setHeader(std::string name, std::string value)
{
    const auto matches = [&](const HttpHeader& h)
    {
        return HttpClient::headerNameEquals(h.name, name);
    };

    std::erase_if(headers, matches);
    headers.push_back({ std::move(name), std::move(value) });
}

} // namespace updraft::io
