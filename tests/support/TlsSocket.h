// +--------------------------------------------------------------------------------------------------+
// | File:        TlsSocket.h                                                                         |
// | Description: The connection of a test to a server, over TLS.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Net.h"
#include "TcpSocket.h"

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <memory>

// A TLS client for the suites, with the parts of QSslSocket they use, on OpenSSL. The handshake moves on each time
// isEncrypted() is asked, and reads and writes wait through Wait::pump, so a server on the suite's own loop keeps up.
// Peer verification is off only when a suite asks for VerifyNone (its certificates are self-signed).

namespace updraft::test
{

class TlsSocket final : public TcpSocket
{
public:
    enum PeerVerifyMode
    {
        VerifyNone,
        VerifyPeer
    };

    ~TlsSocket() override { m_ssl.reset(); }

    void setPeerVerifyMode(PeerVerifyMode mode) { m_verify = mode; }

    void connectToHostEncrypted(const std::string& host, std::uint16_t port)
    {
        m_ssl.reset();
        m_encrypted = false;
        connectToHost(host, port);

        if (m_fd == Net::invalid)
        {
            return;
        }

        m_ctx.reset(SSL_CTX_new(TLS_client_method()));
        SSL_CTX_set_verify(m_ctx.get(), m_verify == VerifyNone ? SSL_VERIFY_NONE : SSL_VERIFY_PEER, nullptr);

        if (m_verify == VerifyPeer)
        {
            SSL_CTX_set_default_verify_paths(m_ctx.get());
        }

        m_ssl.reset(SSL_new(m_ctx.get()));
        SSL_set_fd(m_ssl.get(), int(m_fd));
        SSL_set_tlsext_host_name(m_ssl.get(), host.c_str());
        step();
    }

    // Whether the handshake is done; asking moves it on.
    bool isEncrypted()
    {
        if (!m_encrypted && m_ssl)
        {
            step();
        }

        return m_encrypted;
    }

    std::int64_t write(std::string_view data) override
    {
        const auto ready = [this]
        {
            return isEncrypted();
        };

        if (!m_ssl || !pumpUntil(ready, 10000))
        {
            return -1;
        }

        std::string_view rest = data;

        while (!rest.empty() && m_fd != Net::invalid)
        {
            const int n = SSL_write(m_ssl.get(), rest.data(), int(rest.size()));

            if (n > 0)
            {
                rest.remove_prefix(std::size_t(n));
                continue;
            }

            if (!retry(n))
            {
                fail();
                break;
            }

            Wait::pump(std::chrono::milliseconds(2)); // the peer is slow to take it
        }

        return rest.empty() ? std::int64_t(data.size()) : -1;
    }

    std::string readAll() override
    {
        std::string out;

        char buf[65536];
        while (m_ssl && m_fd != Net::invalid && isEncrypted())
        {
            const int n = SSL_read(m_ssl.get(), buf, int(sizeof buf));

            if (n > 0)
            {
                out.append(buf, std::size_t(n));
                continue;
            }

            if (SSL_get_error(m_ssl.get(), n) == SSL_ERROR_WANT_READ)
            {
                break;
            }

            closeFd(); // close_notify, EOF or a reset
        }

        return out;
    }

    bool waitForReadyRead(int ms = 30000) override
    {
        const auto ready = [this]
        {
            return m_ssl && isEncrypted() && (SSL_pending(m_ssl.get()) > 0 || Net::poll(m_fd, POLLIN, 0) != 0);
        };

        return pumpUntil(ready, ms);
    }

private:
    struct FreeCtx
    {
        void operator()(SSL_CTX* c) const { SSL_CTX_free(c); }
    };

    struct FreeSsl
    {
        void operator()(SSL* s) const { SSL_free(s); }
    };

    void step()
    {
        const int result = SSL_connect(m_ssl.get());

        if (result == 1)
        {
            m_encrypted = true;
            return;
        }

        if (!retry(result))
        {
            fail();
        }
    }

    bool retry(int r) const
    {
        const int result = SSL_get_error(m_ssl.get(), r);

        return result == SSL_ERROR_WANT_READ || result == SSL_ERROR_WANT_WRITE;
    }

    void fail()
    {
        const unsigned long code = ERR_get_error();
        char text[256] = "The TLS connection failed";

        if (code)
        {
            ERR_error_string_n(code, text, sizeof text);
        }

        m_error = text;
        closeFd();
    }

    PeerVerifyMode m_verify = VerifyPeer;
    std::unique_ptr<SSL_CTX, FreeCtx> m_ctx;
    std::unique_ptr<SSL, FreeSsl> m_ssl;
    bool m_encrypted = false;
};

} // namespace updraft::test
