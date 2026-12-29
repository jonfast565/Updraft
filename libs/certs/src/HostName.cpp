#include "updraft/certs/HostName.h"

#include "Handles.h"

#include <openssl/pem.h>

#include <memory>

namespace updraft::certs
{

using tls::Handles;

std::string HostName::of(std::string_view pem)
{
    using Names = std::unique_ptr<GENERAL_NAMES, Handles::Deleter<GENERAL_NAMES_free>>;

    const Handles::Bio bio(BIO_new_mem_buf(pem.data(), int(pem.size())));
    const Handles::Cert cert(bio ? PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr) : nullptr);
    const Names names(
        cert ? static_cast<GENERAL_NAMES*>(X509_get_ext_d2i(cert.get(), NID_subject_alt_name, nullptr, nullptr))
             : nullptr);

    ERR_clear_error();

    for (int i = 0; names && i < sk_GENERAL_NAME_num(names.get()); ++i)
    {
        const GENERAL_NAME* one = sk_GENERAL_NAME_value(names.get(), i);

        if (one->type != GEN_DNS)
        {
            continue;
        }

        const std::string name(reinterpret_cast<const char*>(ASN1_STRING_get0_data(one->d.dNSName)),
                               std::size_t(ASN1_STRING_length(one->d.dNSName)));
        if (!name.empty() && name.find('*') == std::string::npos)
        {
            return name;
        }
    }

    return {};
}

} // namespace updraft::certs
