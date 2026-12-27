// +--------------------------------------------------------------------------------------------------+
// | File:        ScopedHttpClient.h                                                                  |
// | Description: An HttpClient that sends through another one and aborts, when destroyed, every call |
// |              it started that is still in flight: no handler of its owner runs afterwards.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpRequest.h"

#include <memory>
#include <vector>

namespace updraft::io
{

// An HttpClient that sends through another one and aborts, when destroyed, every call it started that is still in
// flight: no handler of its owner runs afterwards. Same threading as the inner client.
class UPDRAFT_IO_EXPORT ScopedHttpClient : public HttpClient
{
public:
    explicit ScopedHttpClient(HttpClient& inner)
        : m_inner(inner)
    {}

    ~ScopedHttpClient() override;
    ScopedHttpClient(const ScopedHttpClient&) = delete;
    ScopedHttpClient& operator=(const ScopedHttpClient&) = delete;
    std::shared_ptr<HttpCall> send(HttpRequest request, Handlers handlers) override;

private:
    HttpClient& m_inner;
    std::vector<std::weak_ptr<HttpCall>> m_calls;
};

} // namespace updraft::io
