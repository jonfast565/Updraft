// +--------------------------------------------------------------------------------------------------+
// | File:        Backend.h                                                                           |
// | Description: One backend and the loop it runs on.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io_curl/CurlHttpClient.h"

#include <cstring>
#include <functional>

namespace updraft::test::httpcases
{

using namespace std::chrono_literals;
using io::HttpClient;

// One backend and the loop it runs on.
class Backend
{
public:
    virtual ~Backend() = default;
    virtual HttpClient& client() = 0;
    virtual void runUntil(const std::function<bool()>& done, int ms) = 0;
    virtual void later(int ms, std::function<void()> f) = 0;
    virtual void setProxy(const io::Proxy& p) = 0;

    virtual io::CurlHttpClient* curl() { return nullptr; }
};

} // namespace updraft::test::httpcases
