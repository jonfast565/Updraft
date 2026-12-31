// +--------------------------------------------------------------------------------------------------+
// | File:        Tls.h                                                                               |
// | Description: https on a system that has none, or only one too old for today's servers: TLS 1.2   |
// |              (Mbed TLS) over any plain connection.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Host.h"
#include "updraft/legacy/RandomPool.h"
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace updraft::legacy
{

// https on a system that has none, or only one too old for today's servers: TLS 1.2 (Mbed TLS) over any plain
// connection. The server must show a certificate for its name from an authority in `roots`, a file of PEM certificates.
class Tls
{
public:
    // `folder`: the client's own, with roots.pem. seed.bin there carries what was gathered over to the next start.
    Tls(Host& host, std::string folder)
        : m_host(host),
          m_folder(std::move(folder))
    {}

    // How this system finds random numbers: small facts and events, or its own source; and its finest clock.
    std::function<void(RandomPool&)> gather;
    std::function<std::uint64_t()> clock;

    // Takes `plain` over. Null with *why when the server cannot be trusted or understood.
    std::unique_ptr<Stream> over(std::unique_ptr<Stream> plain, const std::string& server, std::string* why);

    RandomPool& random() { return m_random; }

private:
    void prepare();

    Host& m_host;
    std::string m_folder;
    RandomPool m_random;
    bool m_prepared = false;
};

} // namespace updraft::legacy
