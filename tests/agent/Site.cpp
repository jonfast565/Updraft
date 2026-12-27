#include "Site.h"

#include "support/Fetch.h"
#include "support/ListOps.h"
#include "support/MapOps.h"

using namespace updraft;

test::Fetch::Answer Site::raw(const std::string& method, const std::string& base, const std::string& path,
                              const std::string& authorization, const std::string& body)
{
    io::HttpRequest request;
    request.method = method;
    request.url = base + path;
    request.body = body;

    if (!authorization.empty())
    {
        request.setHeader("Authorization", authorization);
    }

    return test::Fetch::run(std::move(request));
}
