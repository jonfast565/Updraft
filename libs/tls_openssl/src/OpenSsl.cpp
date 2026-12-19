#include "updraft/tls_openssl/OpenSsl.h"

#include "Handles.h"

#include <openssl/pem.h>

#include <fstream>

namespace updraft::tls {

namespace {

// One connection: two memory BIOs stand in for the socket (the SSL object owns them).
class OpenSslSession final : public Session {
public:
    explicit OpenSslSession(SSL_CTX *ctx) : m_ssl(SSL_new(ctx))
    {
        m_in = BIO_new(BIO_s_mem());
        m_out = BIO_new(BIO_s_mem());
        BIO_set_mem_eof_return(m_in, -1);   // an empty input buffer means "wait for more", not end of stream
        SSL_set_bio(m_ssl.get(), m_in, m_out);
        SSL_set_accept_state(m_ssl.get());
    }

    bool receive(std::string_view cipher, std::string *plain, std::string *why) override
    {
        if (m_failed) return fail(why, "the TLS connection already failed");
        if (!cipher.empty() && BIO_write(m_in, cipher.data(), int(cipher.size())) != int(cipher.size())) return fail(why, "cannot buffer TLS input");
        if (!SSL_is_init_finished(m_ssl.get()) && !handshake(why)) return false;
        if (!SSL_is_init_finished(m_ssl.get())) return true;
        return readPlain(plain, why);
    }

    bool send(std::string_view plain, std::string *why) override
    {
        if (m_failed) return fail(why, "the TLS connection already failed");
        if (!SSL_is_init_finished(m_ssl.get())) {
            m_pending.append(plain);
            return true;
        }
        return write(plain, why);
    }

    void close() override
    {
        if (!m_failed && SSL_is_init_finished(m_ssl.get())) SSL_shutdown(m_ssl.get());
        ERR_clear_error();
    }

    std::string takeOutgoing() override
    {
        std::string out;
        char buf[16 * 1024];
        for (int n; (n = BIO_read(m_out, buf, sizeof buf)) > 0;) out.append(buf, std::size_t(n));
        return out;
    }

    bool peerClosed() const override { return m_peerClosed; }

private:
    bool fail(std::string *why, std::string text)
    {
        m_failed = true;
        if (why) *why = std::move(text);
        return false;
    }
    bool retryable(int ret) const
    {
        const int e = SSL_get_error(m_ssl.get(), ret);
        return e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE;
    }

    bool handshake(std::string *why)
    {
        const int r = SSL_do_handshake(m_ssl.get());
        if (r != 1) return retryable(r) || fail(why, Handles::lastError("TLS handshake failed"));
        const std::string pending = std::move(m_pending);   // answers queued during the handshake go out now
        m_pending.clear();
        return pending.empty() || write(pending, why);
    }

    bool readPlain(std::string *plain, std::string *why)
    {
        char buf[16 * 1024];
        for (;;) {
            const int n = SSL_read(m_ssl.get(), buf, sizeof buf);
            if (n > 0) {
                plain->append(buf, std::size_t(n));
                continue;
            }
            const int e = SSL_get_error(m_ssl.get(), n);
            if (e == SSL_ERROR_ZERO_RETURN) m_peerClosed = true;
            if (e == SSL_ERROR_ZERO_RETURN || e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) return true;
            return fail(why, Handles::lastError("TLS read failed"));
        }
    }

    bool write(std::string_view plain, std::string *why)
    {
        // The output BIO grows as needed, so a write either takes everything or fails.
        if (plain.empty()) return true;
        if (SSL_write(m_ssl.get(), plain.data(), int(plain.size())) == int(plain.size())) return true;
        return fail(why, Handles::lastError("TLS write failed"));
    }

    Handles::Ssl m_ssl;
    BIO *m_in = nullptr;    // owned by m_ssl
    BIO *m_out = nullptr;   // owned by m_ssl
    std::string m_pending;
    bool m_failed = false;
    bool m_peerClosed = false;
};

class OpenSslContext final : public ServerContext {
public:
    explicit OpenSslContext(Handles::Ctx ctx) : m_ctx(std::move(ctx)) {}
    std::unique_ptr<Session> accept() override { return std::make_unique<OpenSslSession>(m_ctx.get()); }

private:
    Handles::Ctx m_ctx;
};

bool readable(const std::string &path) { return std::ifstream(path, std::ios::binary).good(); }

} // namespace

std::unique_ptr<ServerContext> OpenSsl::server(const std::string &certFile, const std::string &keyFile, std::string *err)
{
    if (!readable(certFile) || !readable(keyFile)) { *err = "cannot read the TLS certificate or key"; return nullptr; }
    Handles::Ctx ctx(SSL_CTX_new(TLS_server_method()));
    if (!ctx) { *err = Handles::lastError("cannot create a TLS context"); return nullptr; }
    SSL_CTX_set_min_proto_version(ctx.get(), TLS1_2_VERSION);
    SSL_CTX_set_options(ctx.get(), SSL_OP_NO_COMPRESSION | SSL_OP_NO_RENEGOTIATION | SSL_OP_CIPHER_SERVER_PREFERENCE);
    const auto refuse = [err](std::string text) {
        ERR_clear_error();
        *err = std::move(text);
        return nullptr;
    };
    if (SSL_CTX_use_certificate_chain_file(ctx.get(), certFile.c_str()) != 1) return refuse("no certificate in " + certFile);
    if (SSL_CTX_use_PrivateKey_file(ctx.get(), keyFile.c_str(), SSL_FILETYPE_PEM) != 1)
        return refuse("cannot read the private key " + keyFile + " (RSA or EC, PEM)");
    if (SSL_CTX_check_private_key(ctx.get()) != 1) return refuse("the private key " + keyFile + " does not match " + certFile);
    return std::make_unique<OpenSslContext>(std::move(ctx));
}

bool OpenSsl::writeSelfSigned(const std::string &certFile, const std::string &keyFile, std::string *err, KeyType type)
{
    Handles::Key key(type == KeyType::Ec ? EVP_EC_gen("P-256") : EVP_RSA_gen(2048));
    Handles::Cert x(X509_new());
    if (!key || !x) { *err = Handles::lastError("cannot make a key"); return false; }
    X509_set_version(x.get(), 2);
    ASN1_INTEGER_set(X509_get_serialNumber(x.get()), 1);
    X509_gmtime_adj(X509_getm_notBefore(x.get()), -3600);
    X509_gmtime_adj(X509_getm_notAfter(x.get()), 30L * 24 * 3600);
    X509_set_pubkey(x.get(), key.get());
    X509_NAME *name = X509_get_subject_name(x.get());
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char *>("localhost"), -1, -1, 0);
    X509_set_issuer_name(x.get(), name);
    X509V3_CTX v3;
    X509V3_set_ctx_nodb(&v3);
    X509V3_set_ctx(&v3, x.get(), x.get(), nullptr, nullptr, 0);
    Handles::Ext san(X509V3_EXT_conf_nid(nullptr, &v3, NID_subject_alt_name, "DNS:localhost,IP:127.0.0.1"));
    if (!san || !X509_add_ext(x.get(), san.get(), -1) || !X509_sign(x.get(), key.get(), EVP_sha256())) {
        *err = Handles::lastError("cannot sign the certificate");
        return false;
    }
    Handles::Bio c(BIO_new_file(certFile.c_str(), "w")), k(BIO_new_file(keyFile.c_str(), "w"));
    if (!c || !k || !PEM_write_bio_X509(c.get(), x.get()) || !PEM_write_bio_PrivateKey(k.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr)) {
        *err = Handles::lastError("cannot write the certificate or key");
        return false;
    }
    return true;
}

} // namespace updraft::tls
