#include "updraft/io/Http.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::io
{

namespace
{

std::string find(const std::vector<HttpHeader>& headers, std::string_view name)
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

} // namespace

bool HttpClient::headerNameEquals(std::string_view a, std::string_view b)
{
    return base::Text::lower(a) == base::Text::lower(b);
}

std::string HttpRequest::header(std::string_view name) const
{
    return find(headers, name);
}

std::string HttpResponse::header(std::string_view name) const
{
    return find(headers, name);
}

void HttpRequest::setHeader(std::string name, std::string value)
{
    std::erase_if(headers,
                  [&](const HttpHeader& h)
                  {
                      return HttpClient::headerNameEquals(h.name, name);
                  });
    headers.push_back({ std::move(name), std::move(value) });
}

} // namespace updraft::io
