// +--------------------------------------------------------------------------------------------------+
// | File:        Download.h                                                                          |
// | Description: One file from a server, as a stream to read.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// One file from a server, as a stream to read. Everything a server says is untrusted: this only takes the bytes off the
// wire, and whoever reads them checks the signature or the SHA-256.
class UPDRAFT_LEGACY_EXPORT Download : public Stream
{
public:
    static constexpr std::size_t kMaxHead = 16 * 1024;

    static constexpr int kMostHops = 5;
    static constexpr std::string_view kMissing = "it does not have that file";

    // Asks for `file` (http:, https: or gopher:), and follows a server that says it is elsewhere. Null with *why when
    // the server cannot be reached or does not have it. With `body`, it is sent there first (HTTP only), and nowhere
    // else.
    static std::unique_ptr<Stream> open(Host& host, const Address& file, std::string* why,
                                        const std::string* body = nullptr);

    // A connection to the server of `file`, through its proxy and secured where the address says so.
    static std::unique_ptr<Stream> connected(Host& host, const Address& file, std::string* why);

    // The answer's length from an HTTP head without its last empty line; -1 when the server did not say. nullopt with
    // *why for anything but a plain 200.
    static std::optional<std::int64_t> length(std::string_view head, std::string* why);
    // A gopher server has no codes: it answers with a menu of one line that starts with a 3.
    static bool gopherError(std::string_view answer);

    std::ptrdiff_t read(char* to, std::size_t max) override;

    bool write(const char*, std::size_t) override { return false; }

    bool finish() override { return true; }

private:
    Download(Host& host, std::unique_ptr<Stream> server)
        : m_host(host),
          m_server(std::move(server)),
          m_started(host.uptimeSeconds())
    {}

    // One server's answer. `elsewhere`: where it sends the client instead.
    static std::unique_ptr<Stream> ask(Host& host, const Address& file, const std::string* body, std::string* elsewhere,
                                       std::string* why);
    static std::unique_ptr<Stream> fetched(Host& host, const Address& file, std::string* elsewhere, std::string* why);
    static bool tunnel(Host& host, Stream& proxy, const Address& file, const Proxy& p, std::string* why);
    static std::string locationOf(std::string_view head);
    bool startHttp(const Address& file, const std::optional<Proxy>& proxy, const std::string* body,
                   std::string* elsewhere, std::string* why);
    bool startGopher(const Address& file, std::string* why);
    std::ptrdiff_t receive(); // the next bytes into m_waiting; as Stream::read
    bool tooSlow() const;

    Host& m_host;
    std::unique_ptr<Stream> m_server;
    std::int64_t m_started;
    std::int64_t m_received = 0;
    std::int64_t m_left = -1; // of the body; -1: until the server closes
    std::string m_waiting;    // received, not read yet
    bool m_ended = false;
};

} // namespace updraft::legacy
