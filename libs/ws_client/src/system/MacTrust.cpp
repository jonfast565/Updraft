#include "MacTrust.h"
#include "../CfRelease.h"

#include <Security/Security.h>
#include <memory>
#include <type_traits>

namespace updraft::ws
{

namespace
{

template <class T>
using Cf = std::unique_ptr<std::remove_pointer_t<T>, CfRelease>;

bool append(CFMutableArrayRef to, X509* cert)
{
    unsigned char* der = nullptr;
    const int n = i2d_X509(cert, &der);

    if (n <= 0)
    {
        return false;
    }

    const Cf<CFDataRef> data(CFDataCreate(nullptr, der, n));

    OPENSSL_free(der);

    const Cf<SecCertificateRef> c(SecCertificateCreateWithData(nullptr, data.get()));

    if (c)
    {
        CFArrayAppendValue(to, c.get());
    }

    return c != nullptr;
}

// The chain the server sent, judged by macOS (its roots, the administrator's, and its own settings).
int judge(X509_STORE_CTX* ctx, void* hostName)
{
    const auto& host = *static_cast<std::string*>(hostName);
    const Cf<CFMutableArrayRef> chain(CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks));
    bool ok = append(chain.get(), X509_STORE_CTX_get0_cert(ctx));

    STACK_OF(X509)* more = X509_STORE_CTX_get0_untrusted(ctx);

    for (int i = 0; ok && i < sk_X509_num(more); ++i)
    {
        if (X509* result = sk_X509_value(more, i); result != X509_STORE_CTX_get0_cert(ctx))
        {
            ok = append(chain.get(), result);
        }
    }

    const Cf<CFStringRef> name(CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(host.data()),
                                                       CFIndex(host.size()), kCFStringEncodingUTF8, false));
    const Cf<SecPolicyRef> policy(SecPolicyCreateSSL(true, name.get()));
    SecTrustRef raw = nullptr;

    ok = ok && SecTrustCreateWithCertificates(chain.get(), policy.get(), &raw) == errSecSuccess;

    const Cf<SecTrustRef> trust(raw);

    ok = ok && SecTrustEvaluateWithError(trust.get(), nullptr);
    X509_STORE_CTX_set_error(ctx, ok ? X509_V_OK : X509_V_ERR_CERT_UNTRUSTED);
    return ok ? 1 : 0;
}

}

bool MacTrust::apply(boost::asio::ssl::context& ctx, const std::string& host)
{
    const auto freeName = [](void*, void* p, CRYPTO_EX_DATA*, int, long, void*)
    {
        delete static_cast<std::string*>(p);
    };

    static const int slot = SSL_CTX_get_ex_new_index(0, nullptr, nullptr, nullptr, freeName);
    auto* name = new std::string(host);

    if (SSL_CTX_set_ex_data(ctx.native_handle(), slot, name) != 1)
    {
        delete name;
        return false;
    }

    SSL_CTX_set_cert_verify_callback(ctx.native_handle(), &judge, name); // freed with the context
    return true;
}

} // namespace updraft::ws
