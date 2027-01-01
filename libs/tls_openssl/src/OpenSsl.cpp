#include "updraft/tls_openssl/OpenSsl.h"

#include "Handles.h"
#include "updraft/base/Crypto.h"

#include <openssl/pem.h>

#include <fstream>

namespace updraft::tls
{

bool OpenSsl::readable(const std::string& path)
{
    return std::ifstream(path, std::ios::binary).good();
}

ssl_ctx_st* OpenSsl::serverContext(const std::string& certFile, const std::string& keyFile, std::string* err)
{
    if (!readable(certFile) || !readable(keyFile))
    {
        *err = "cannot read the TLS certificate or key";

        return nullptr;
    }

    Handles::Ctx ctx(SSL_CTX_new(TLS_server_method()));

    if (!ctx)
    {
        *err = Handles::lastError("cannot create a TLS context");

        return nullptr;
    }

    SSL_CTX_set_min_proto_version(ctx.get(), TLS1_2_VERSION);
    SSL_CTX_set_options(ctx.get(), SSL_OP_NO_COMPRESSION | SSL_OP_NO_RENEGOTIATION | SSL_OP_CIPHER_SERVER_PREFERENCE);

    const auto refuse = [err](std::string text)
    {
        ERR_clear_error();

        *err = std::move(text);

        return static_cast<ssl_ctx_st*>(nullptr);
    };

    if (SSL_CTX_use_certificate_chain_file(ctx.get(), certFile.c_str()) != 1)
    {
        return refuse("no certificate in " + certFile);
    }

    if (SSL_CTX_use_PrivateKey_file(ctx.get(), keyFile.c_str(), SSL_FILETYPE_PEM) != 1)
    {
        return refuse("cannot read the private key " + keyFile + " (RSA or EC, PEM)");
    }

    if (SSL_CTX_check_private_key(ctx.get()) != 1)
    {
        return refuse("the private key " + keyFile + " does not match " + certFile);
    }

    return ctx.release();
}

std::string OpenSsl::keyHash(const std::string& certFile)
{
    const Handles::Bio file(BIO_new_file(certFile.c_str(), "r"));
    const Handles::Cert cert(file ? PEM_read_bio_X509(file.get(), nullptr, nullptr, nullptr) : nullptr);

    ERR_clear_error();

    if (!cert)
    {
        return {};
    }

    unsigned char* der = nullptr;
    const int size = i2d_X509_PUBKEY(X509_get_X509_PUBKEY(cert.get()), &der);
    const std::string key =
        size > 0 ? std::string(reinterpret_cast<const char*>(der), std::size_t(size)) : std::string();

    OPENSSL_free(der);
    return key.empty() ? std::string() : base::Crypto::sha256Hex(key);
}

bool OpenSsl::writeSelfSigned(const std::string& certFile, const std::string& keyFile, std::string* err, KeyType type,
                              int days)
{
    Handles::Key key(type == KeyType::Ec ? EVP_EC_gen("P-256") : EVP_RSA_gen(2048));
    Handles::Cert cert(X509_new());

    if (!key || !cert)
    {
        *err = Handles::lastError("cannot make a key");

        return false;
    }

    X509_set_version(cert.get(), 2);
    ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), 1);
    X509_gmtime_adj(X509_getm_notBefore(cert.get()), -3600);
    X509_gmtime_adj(X509_getm_notAfter(cert.get()), long(days) * 24 * 3600);
    X509_set_pubkey(cert.get(), key.get());

    X509_NAME* name = X509_get_subject_name(cert.get());

    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("localhost"), -1, -1,
                               0);
    X509_set_issuer_name(cert.get(), name);

    X509V3_CTX v3;

    X509V3_set_ctx_nodb(&v3);
    X509V3_set_ctx(&v3, cert.get(), cert.get(), nullptr, nullptr, 0);

    Handles::Ext san(X509V3_EXT_conf_nid(nullptr, &v3, NID_subject_alt_name, "DNS:localhost,IP:127.0.0.1"));
    Handles::Ext use(X509V3_EXT_conf_nid(nullptr, &v3, NID_ext_key_usage,
                                         "serverAuth")); // macOS trusts no server certificate without it
    if (!san || !use || !X509_add_ext(cert.get(), san.get(), -1) || !X509_add_ext(cert.get(), use.get(), -1) ||
        !X509_sign(cert.get(), key.get(), EVP_sha256()))
    {
        *err = Handles::lastError("cannot sign the certificate");

        return false;
    }

    Handles::Bio bio(BIO_new_file(certFile.c_str(), "w"));
    Handles::Bio currentBio(BIO_new_file(keyFile.c_str(), "w"));
    if (!bio || !currentBio || !PEM_write_bio_X509(bio.get(), cert.get()) ||
        !PEM_write_bio_PrivateKey(currentBio.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr))
    {
        *err = Handles::lastError("cannot write the certificate or key");

        return false;
    }

    return true;
}

} // namespace updraft::tls
