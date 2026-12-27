// +--------------------------------------------------------------------------------------------------+
// | File:        Names.h                                                                             |
// | Description: The names in a certificate, as Windows writes them.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <mbedtls/md.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/oid.h>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// The names in a certificate, as Windows writes them.
class Names
{
public:
    template <std::size_t N>
    static constexpr std::string_view oid(const char (&s)[N])
    {
        return { s, N - 1 };
    }

public:
    explicit Names(std::string_view der)
    {
        mbedtls_x509_crt_init(&m_certificate);
        m_known = mbedtls_x509_crt_parse_der_nocopy(&m_certificate, reinterpret_cast<const unsigned char*>(der.data()),
                                                    der.size()) == 0;
    }

    ~Names() { mbedtls_x509_crt_free(&m_certificate); }

    Names(const Names&) = delete;
    Names& operator=(const Names&) = delete;

    const mbedtls_x509_crt& certificate() const { return m_certificate; }

    std::string common() const;

    // The last part first. "" when it has a part there is no short word for.
    std::string whole() const;

private:
    const mbedtls_x509_name* first() const { return m_known ? &m_certificate.subject : nullptr; }

    static std::string value(const mbedtls_x509_name& n)
    {
        return { reinterpret_cast<const char*>(n.val.p), n.val.len };
    }

    static std::string key(const mbedtls_x509_name& n);

    static std::string quoted(const std::string& v);

    mbedtls_x509_crt m_certificate;
    bool m_known = false;
};

} // namespace updraft::legacy
