// +--------------------------------------------------------------------------------------------------+
// | File:        KeptLine.h                                                                          |
// | Description: The connection to the fleet server that stays open from one request to the next:    |
// |              making one costs an old computer more than all the rest.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace updraft::legacy
{

// The connection to the fleet server that stays open from one request to the next: making one costs an old computer
// more than all the rest. Where it can't stay open, because the server or a proxy ends it, each request has its own.
class UPDRAFT_LEGACY_EXPORT KeptLine
{
public:
    explicit KeptLine(Host& host)
        : m_host(host)
    {}

    // The answer's body, or nullopt with *why. Each request must be one that may arrive twice, or that the server
    // refuses the second time.
    std::optional<std::string> post(const Address& server, const std::string& body, std::size_t most, std::string* why);

private:
    enum class Told
    {
        Answer,
        Silence, // not a byte came: the server had ended the connection
        Failure
    };

    Told ask(const Address& to, const std::string& body, std::size_t most, std::string* answer, std::string* why);
    bool stillOpen(const Address& to) const;

    static constexpr std::int64_t kUnused = 45; // seconds; the server lets go after a minute

    Host& m_host;
    std::unique_ptr<Stream> m_server;
    std::string m_place; // where it leads
    std::int64_t m_used = 0;
};

} // namespace updraft::legacy
