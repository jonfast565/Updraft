#pragma once
#include "updraft/tls/Export.h"

#include <memory>
#include <string>
#include <string_view>

namespace updraft::tls {

// The server side of one TLS connection over memory buffers: the transport moves ciphertext between the socket and the
// session, the session hands back plaintext. No socket, no threads; one connection's session is used from one thread.
// Implementations are adapters over a TLS library (libs/tls_openssl).
class UPDRAFT_TLS_EXPORT Session {
public:
    virtual ~Session() = default;
    // Ciphertext from the peer. Decrypted application bytes are appended to *plain. False when the connection
    // cannot go on (a failed handshake, a bad record); *why says why. A clean close_notify sets peerClosed().
    virtual bool receive(std::string_view cipher, std::string *plain, std::string *why) = 0;
    virtual bool send(std::string_view plain, std::string *why) = 0;   // queued until the handshake is done
    virtual void close() = 0;                     // sends close_notify
    virtual std::string takeOutgoing() = 0;       // ciphertext for the peer, empty when there is none
    virtual bool peerClosed() const = 0;
};

// The certificate chain and key a server presents; makes one Session per accepted connection.
class UPDRAFT_TLS_EXPORT ServerContext {
public:
    virtual ~ServerContext() = default;
    virtual std::unique_ptr<Session> accept() = 0;
};

} // namespace updraft::tls
