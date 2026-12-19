#pragma once
#include "updraft/base/Result.h"
#include "updraft/io/Http.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace updraft {

struct HttpResult {
    int status = 0;
    std::string body;
    std::vector<io::HttpHeader> headers;
    std::string header(std::string_view name) const;   // case-insensitive; "" if absent
};

// A GET through any io::HttpClient (which must outlive it), redirects followed by hand through base::Redirect (at most
// 5 hops): the Authorization header is dropped once a hop leaves the first origin, and https never goes to http.
// Bodies larger than maxBytes end with Error::TooLarge. Any final HTTP status is a success; callers map it.
class HttpGet {
public:
    using Done = std::function<void(base::Result<HttpResult>)>;
    static void run(io::HttpClient &client, io::HttpRequest request, std::int64_t maxBytes, Done done);
    static constexpr int kMaxHops = 5;
};

} // namespace updraft
