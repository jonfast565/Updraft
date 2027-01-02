// +--------------------------------------------------------------------------------------------------+
// | File:        MdFree.h                                                                            |
// | Description: The class MdFree                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>

namespace updraft::build_pool
{

struct MdFree
{
    void operator()(EVP_MD_CTX* p) const { EVP_MD_CTX_free(p); }
};

} // namespace updraft::build_pool
