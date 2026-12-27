#include "Site.h"

#include "support/Fetch.h"
#include "support/ListOps.h"
#include "support/MapOps.h"

using namespace updraft;

test::Fetch::Answer Site::raw(const std::string& method, const std::string& base, const std::string& path,
                              const std::string& authorization, const std::string& body)
{
    io::HttpRequest r;
    r.method = method;
    r.url = base + path;
    r.body = body;

    if (!authorization.empty())
    {
        r.setHeader("Authorization", authorization);
    }

    return test::Fetch::run(std::move(r));
}
