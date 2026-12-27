// +--------------------------------------------------------------------------------------------------+
// | File:        GopherServer.h                                                                      |
// | Description: One request per connection: a line with the selector comes in, the file goes out,   |
// |              byte for byte.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/gopher_server/Export.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::gopher
{

// One request per connection: a line with the selector comes in, the file goes out, byte for byte. Gopher has no
// encryption and no way to say who is asking, so it is only for files anyone may have.
class UPDRAFT_GOPHER_SERVER_EXPORT GopherServer
{
public:
    struct Options
    {
        std::string bindAddress = "127.0.0.1";
        std::uint16_t port = 70; // 0 = any free port
        std::size_t maxConnections = 128;
        std::size_t maxPerAddress = 16;
        std::chrono::milliseconds patience{ 30'000 }; // for the request, and for each block of the answer
    };

    // The path of the file a selector stands for; nullopt = there is none. The selector is untrusted. Called on the
    // server's own thread.
    using Find = std::function<std::optional<std::string>(const std::string& selector)>;

    GopherServer(Options options, Find find);
    ~GopherServer();
    GopherServer(const GopherServer&) = delete;
    GopherServer& operator=(const GopherServer&) = delete;
    bool start(std::string* err);
    std::uint16_t port() const;

    static constexpr std::size_t kLongestRequest = 1024;

private:
    class Impl;
    std::unique_ptr<Impl> m;
};

} // namespace updraft::gopher
