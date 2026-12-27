#include "Authorities.h"

#include "Clock.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Files.h"

#include <mbedtls/oid.h>

namespace updraft::legacy
{

namespace
{

std::string_view text(const mbedtls_x509_buf& b)
{
    return { reinterpret_cast<const char*>(b.p), b.len };
}

} // namespace

const unsigned char* Authorities::bytes(std::string_view s)
{
    return reinterpret_cast<const unsigned char*>(s.data());
}

// One look at the whole way up. The library judges by today; what counts is `when`.
struct Authorities::Pass
{
    const mbedtls_x509_time* when;
    std::vector<const mbedtls_x509_crt*> way; // from the signer to the authority

    static bool good(const mbedtls_x509_crt& c, const mbedtls_x509_time& t)
    {
        return mbedtls_x509_time_cmp(&c.valid_from, &t) <= 0 && mbedtls_x509_time_cmp(&t, &c.valid_to) <= 0;
    }
};

Authorities::Authorities(Host& host, const std::string& folder)
    : m_host(host)
{
    Clock::use(host);
    mbedtls_x509_crt_init(&m_roots);
    mbedtls_x509_crl_init(&m_revoked);
    load(host.paths().join(folder, "roots.pem"));
    load(host.paths().join(folder, "signers.pem"));
}

Authorities::~Authorities()
{
    mbedtls_x509_crt_free(&m_roots);
    mbedtls_x509_crl_free(&m_revoked);
}

bool Authorities::load(const std::string& file)
{
    constexpr std::size_t kMax = 2 << 20;
    std::string ignored;
    const auto pem = Files::read(m_host, file, kMax, &ignored);
    return pem && mbedtls_x509_crt_parse(&m_roots, bytes(*pem), pem->size() + 1) >= 0;
}

int Authorities::each(void* pass, mbedtls_x509_crt* one, int depth, std::uint32_t* flags)
{
    Pass& otherPass = *static_cast<Pass*>(pass);

    if (otherPass.way.size() <= std::size_t(depth))
    {
        otherPass.way.resize(std::size_t(depth) + 1);
    }

    otherPass.way[std::size_t(depth)] = one;
    *flags &= ~std::uint32_t(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);

    if (!Pass::good(*one, *otherPass.when))
    {
        *flags |= MBEDTLS_X509_BADCERT_EXPIRED;
    }

    return 0;
}

std::string Authorities::problem(const Cms::Chain& chain, std::string_view purpose, const mbedtls_x509_time& when,
                                 bool revocation)
{
    struct Certificates : mbedtls_x509_crt
    {
        Certificates() { mbedtls_x509_crt_init(this); }

        ~Certificates() { mbedtls_x509_crt_free(this); }
    } all;

    for (const std::string_view one : chain)
    {
        mbedtls_x509_crt_parse_der(&all, bytes(one), one.size()); // what it does not know is left out
    }

    // The library lets a certificate without the extension pass for any purpose.
    if (!mbedtls_x509_crt_has_ext_type(&all, MBEDTLS_X509_EXT_EXTENDED_KEY_USAGE) ||
        mbedtls_x509_crt_check_extended_key_usage(&all, purpose.data(), purpose.size()) != 0)
    {
        return "its certificate is not made for this";
    }

    const auto verify = [&](mbedtls_x509_crl* revoked, Pass* pass)
    {
        std::uint32_t flags = 0;
        const int result = mbedtls_x509_crt_verify_with_profile(
            &all, &m_roots, revoked, &mbedtls_x509_crt_profile_default, nullptr, &flags, &Authorities::each, pass);
        return result != 0 && flags == 0 ? std::uint32_t(MBEDTLS_X509_BADCERT_OTHER) : flags;
    };

    Pass pass
    {
        &when,
        {}
    };

    const std::uint32_t bad = verify(nullptr, &pass);

    if (bad & ~std::uint32_t(MBEDTLS_X509_BADCERT_EXPIRED))
    {
        return "this computer doesn't trust its certificate issuer";
    }

    if (bad)
    {
        return "its certificate was not valid on that day. Check this computer's clock.";
    }

    if (!revocation)
    {
        return {};
    }

    for (std::size_t i = 0; i + 1 < pass.way.size(); ++i)
    {
        if (const std::string why = fetch(*pass.way[i]); !why.empty())
        {
            return "whether its certificate was revoked could not be checked: " + why;
        }
    }

    Pass again
    {
        &when,
        {}
    };

    const std::uint32_t now = verify(&m_revoked, &again);

    if (now & MBEDTLS_X509_BADCERT_REVOKED)
    {
        return "its certificate was revoked";
    }

    return now ? "whether its certificate was revoked could not be checked: the list is not good" : std::string();
}

std::string Authorities::fetch(const mbedtls_x509_crt& of)
{
    constexpr std::size_t kMax = 8 << 20;
    std::string why = "it does not say where to ask";

    for (const std::string& where : lists(of))
    {
        const auto address = Address::parse(where, m_host.paths(), &why);
        const auto list = address && address->web() ? Files::read(m_host, *address, kMax, &why) : std::nullopt;

        if (!list)
        {
            continue;
        }

        const int result = mbedtls_x509_crl_parse_der(&m_revoked, bytes(*list), list->size());
        const mbedtls_x509_crl* last = &m_revoked;

        while (last->next)
        {
            last = last->next;
        }

        if (result == 0 && text(last->issuer_raw) == text(of.issuer_raw))
        {
            return {};
        }

        why = "the answer from " + address->server() + " is not its authority's list";
    }

    return why;
}

// CRLDistributionPoints: a sequence of points, each with names, of which only web addresses are of use.
std::vector<std::string> Authorities::lists(const mbedtls_x509_crt& of)
{
    constexpr std::string_view kLists(MBEDTLS_OID_CRL_DISTRIBUTION_POINTS,
                                      MBEDTLS_OID_SIZE(MBEDTLS_OID_CRL_DISTRIBUTION_POINTS));
    constexpr int kBoolean = 1;
    constexpr int kUri = Der::tagged(6, false);
    std::vector<std::string> found;

    for (Der all = Der(text(of.v3_ext)).in(Der::kSequence); all.more();)
    {
        Der one = all.in(Der::kSequence);
        const bool these = one.take(Der::kOid) == kLists;

        if (one.at(kBoolean))
        {
            one.take(kBoolean);
        }

        if (!these)
        {
            continue;
        }

        for (Der points = Der(one.take(Der::kOctets)).in(Der::kSequence); points.more();)
        {
            Der point = points.in(Der::kSequence);

            if (!point.at(Der::tagged(0)))
            {
                continue;
            }

            Der name = point.in(Der::tagged(0));
            for (Der names = name.at(Der::tagged(0)) ? name.in(Der::tagged(0)) : Der({}); names.more();)
            {
                const bool uri = names.at(kUri);
                const std::string_view any = names.any();
                if (uri && any.starts_with("http://"))
                {
                    found.emplace_back(any);
                }
            }
        }
    }

    return found;
}

} // namespace updraft::legacy
