// +--------------------------------------------------------------------------------------------------+
// | File:        PinnedKey.h                                                                         |
// | Description: Lets a TLS server in when its certificate has one certain key, whoever issued it    |
// |              and whatever name is in it.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <boost/asio/ssl/verify_context.hpp>
#include <string>

namespace updraft::ws
{

// Lets a TLS server in when its certificate has one certain key, whoever issued it and whatever name is in it.
class PinnedKey
{
public:
    explicit PinnedKey(std::string sha256) // of its SubjectPublicKeyInfo, 64 hex digits
        : m_sha256(std::move(sha256))
    {}

    bool operator()(bool good, boost::asio::ssl::verify_context& context) const;

private:
    std::string m_sha256;
};

} // namespace updraft::ws
