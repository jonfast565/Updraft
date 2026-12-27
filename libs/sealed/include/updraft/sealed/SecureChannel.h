// +--------------------------------------------------------------------------------------------------+
// | File:        SecureChannel.h                                                                     |
// | Description: XChaCha20-Poly1305 records in both directions, a key for each.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::sealed
{

// XChaCha20-Poly1305 records in both directions, a key for each. A record is its counter and the sealed bytes; the
// counter must be exactly the next one, so a record that was dropped, repeated, reordered or changed ends the session.
class UPDRAFT_SEALED_EXPORT SecureChannel
{
public:
    SecureChannel() = default;
    SecureChannel(std::string sendKey, std::string receiveKey, std::string context);
    ~SecureChannel();
    SecureChannel(SecureChannel&&) = default;
    SecureChannel& operator=(SecureChannel&&) = default;

    std::string seal(std::string_view plain);
    std::optional<std::string> open(std::string_view record);

private:
    static std::string nonceFor(std::uint64_t n);

    std::string m_sendKey;
    std::string m_receiveKey;
    std::string m_context;
    std::uint64_t m_sent = 0;
    std::uint64_t m_received = 0;
};

} // namespace updraft::sealed
