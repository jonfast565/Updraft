// +--------------------------------------------------------------------------------------------------+
// | File:        HttpClient.h                                                                        |
// | Description: Callbacks run on the thread that called send() (the backend's event loop).          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/io/Export.h"
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpRequest.h"
#include "updraft/io/HttpResponse.h"

#include <functional>
#include <memory>
#include <string_view>

namespace updraft::io
{

// Callbacks run on the thread that called send() (the backend's event loop). Backends never follow redirects: a 3xx
// arrives like any other response, so redirect policy (origin checks, dropping credentials) stays with the caller.
// Transport failures (refused, reset, timed out, closed early) end in onDone with Error::Kind::Network, also when a
// status had already arrived (httpStatus is then set); an HTTP error status is a response, not an error.
class UPDRAFT_IO_EXPORT HttpClient
{
public:
    struct Handlers
    {
        std::function<bool(const HttpResponse&)> onResponse; // headers are in; false aborts (Cancelled)
        // Push mode: body bytes as they come; false aborts (Cancelled). Without onData the call is in pull mode:
        // onReadable says bytes are waiting and the caller reads them from the HttpCall (at its own pace).
        std::function<bool(std::string_view chunk)> onData;
        std::function<void()> onReadable;
        std::function<void(const base::Error* error)> onDone; // exactly once (unless aborted); nullptr = complete
    };

    virtual ~HttpClient() = default;
    virtual std::shared_ptr<HttpCall> send(HttpRequest request, Handlers handlers) = 0;

    static bool headerNameEquals(std::string_view a, std::string_view b);
};

} // namespace updraft::io
