#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/io/Http.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <string>

namespace updraft::accounts
{

// One blocking HTTP exchange with a server that may be slow, down or hostile: a limit on the whole time and on the size,
// and a redirect is a failure (a provider's addresses come from its own discovery document, never from a redirect).
class UPDRAFT_ACCOUNTS_EXPORT BoundedFetch
{
public:
    struct Limits
    {
        std::chrono::milliseconds total{ 10000 };
        std::size_t bytes = 512 * 1024;
    };

    struct Reply
    {
        int status = 0; // 0: no usable answer, `error` says why
        std::string body, error;
    };

    static Reply run(io::HttpRequest request, const Limits& limits, const std::atomic<bool>* stop = nullptr);
};

} // namespace updraft::accounts
