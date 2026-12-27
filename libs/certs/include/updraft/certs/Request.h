// +--------------------------------------------------------------------------------------------------+
// | File:        Request.h                                                                           |
// | Description: A request for a certificate (PKCS #10): an id and a public key, signed with the     |
// |              private key, which stays where it was made.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::certs
{

// A request for a certificate (PKCS #10): an id and a public key, signed with the private key, which stays where it was
// made.
class UPDRAFT_CERTS_EXPORT Request
{
public:
    // PEM; "" when `secretKey` is not a whole Ed25519 key or the name can't be used.
    static std::string make(const std::string& name, std::string_view secretKey);
    // Refused unless whoever sent it holds the private key.
    static std::optional<Request> parse(std::string_view pem, std::string* why);

    const std::string& name() const { return m_name; }

    const std::string& key() const { return m_key; }

private:
    std::string m_name;
    std::string m_key;
};

} // namespace updraft::certs
