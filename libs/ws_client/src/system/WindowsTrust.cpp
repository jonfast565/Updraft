#include "WindowsTrust.h"

#include <windows.h>
#include <wincrypt.h>

namespace updraft::ws
{

bool WindowsTrust::apply(boost::asio::ssl::context& ctx, const std::string& host)
{
    const HCERTSTORE roots = CertOpenSystemStoreW(0, L"ROOT");

    if (!roots)
    {
        return false;
    }

    X509_STORE* store = SSL_CTX_get_cert_store(ctx.native_handle());
    for (PCCERT_CONTEXT c = nullptr; (c = CertEnumCertificatesInStore(roots, c)) != nullptr;)
    {
        const unsigned char* der = c->pbCertEncoded;
        X509* result = d2i_X509(nullptr, &der, long(c->cbCertEncoded));

        if (!result)
        {
            continue;
        }

        X509_STORE_add_cert(store, result);
        X509_free(result);
    }

    CertCloseStore(roots, 0);
    ERR_clear_error(); // roots that are in the store twice
    ctx.set_verify_callback(boost::asio::ssl::host_name_verification(host));
    return true;
}

} // namespace updraft::ws
