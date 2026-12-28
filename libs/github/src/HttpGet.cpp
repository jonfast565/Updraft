#include "HttpGet.h"

#include "Get.h"
#include "updraft/base/Redirect.h"
#include "updraft/base/Text.h"

#include <memory>

namespace updraft
{

void HttpGet::run(io::HttpClient& client, io::HttpRequest request, std::int64_t maxBytes, Done done)
{
    auto get = std::make_shared<Get>(client, request.url, maxBytes, std::move(done));

    get->run(std::move(request), kMaxHops);
}

} // namespace updraft
