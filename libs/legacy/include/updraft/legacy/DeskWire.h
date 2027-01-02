// +--------------------------------------------------------------------------------------------------+
// | File:        DeskWire.h                                                                          |
// | Description: The connection of a live session that stays open, both ways at once: a WebSocket to |
// |              the fleet server's relay.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/model/LineProof.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// The connection of a live session that stays open, both ways at once: a WebSocket to the fleet server's relay. Nothing
// here waits for the other side, but for write() while the system's own buffers are full. The messages are sealed end
// to end; that it is still the same server at the other end is proven every few seconds (LineProof).
class UPDRAFT_LEGACY_EXPORT DeskWire
{
public:
    // `sealed`: the request that proves which computer this is. Null with *why where something on the way allows no
    // such connection: then single requests do.
    static std::unique_ptr<DeskWire> open(Host& host, const Address& place, const std::string& sealed,
                                          const std::string& link, LineProof proof, std::string* why);

    bool up() const { return m_up; } // the server's first word has come: until then requests go on

    bool answered() const { return m_accepted; } // the server took the request for it

    bool send(std::string_view message);      // false: the connection is over
    bool take(std::vector<std::string>* out); // what has come since; false as above
    void close();                             // once everything is sent

private:
    enum class Kind
    {
        More = 0,
        Binary = 2,
        Close = 8,
        Ping = 9,
        Pong = 10
    };

    DeskWire(Host& host, std::unique_ptr<Stream> server, LineProof proof, std::string link)
        : m_host(host),
          m_server(std::move(server)),
          m_proof(std::move(proof)),
          m_link(std::move(link)),
          m_proven(host.uptimeSeconds()),
          m_asked(m_proven)
    {}

    bool accepted(); // the head of the answer, once it is there; false: no such line
    bool frame(Kind kind, std::string_view data);
    bool opened(std::vector<std::string>* out); // the whole frames in m_in
    bool heard(Kind kind, bool last, std::string_view data, std::vector<std::string>* out);
    bool prove();

    static constexpr std::size_t kMost = 1024 * 1024; // of one message
    static constexpr std::size_t kMaxHead = 16 * 1024;

    Host& m_host;
    std::unique_ptr<Stream> m_server;
    LineProof m_proof;
    std::string m_link;
    bool m_accepted = false;
    bool m_up = false;
    std::int64_t m_proven; // when the server last proved itself, in seconds
    std::int64_t m_asked;
    std::string m_in;   // not a whole frame yet
    std::string m_part; // of a message in several frames
};

} // namespace updraft::legacy
