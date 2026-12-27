#include "Cms.h"

#include <mbedtls/asn1.h>
#include <mbedtls/oid.h>

namespace updraft::legacy
{

namespace
{

const unsigned char* bytes(std::string_view s)
{
    return reinterpret_cast<const unsigned char*>(s.data());
}

constexpr std::string_view kSignedData("\x2A\x86\x48\x86\xF7\x0D\x01\x07\x02", 9);
constexpr std::string_view kContentType("\x2A\x86\x48\x86\xF7\x0D\x01\x09\x03", 9),
    kMessageDigest("\x2A\x86\x48\x86\xF7\x0D\x01\x09\x04", 9);

} // namespace

std::string_view Der::whole(int tag)
{
    const std::string_view before = m_left, inner = take(tag);
    return m_bad ? std::string_view() : before.substr(0, std::size_t(inner.data() + inner.size() - before.data()));
}

std::string_view Der::any()
{
    return take(more() ? static_cast<unsigned char>(m_left[0]) : -1);
}

std::string_view Der::take(int tag)
{
    unsigned char* p = const_cast<unsigned char*>(bytes(m_left)); // only read
    const unsigned char* const end = p + m_left.size();
    std::size_t length = 0;

    if (m_bad || !more() || mbedtls_asn1_get_tag(&p, end, &length, tag) != 0)
    {
        m_bad = true;
        m_left = {};
        return {};
    }

    const std::string_view inner(reinterpret_cast<const char*>(p), length);
    m_left = m_left.substr(std::size_t(inner.data() - m_left.data()) + length);
    return inner;
}

std::optional<Cms> Cms::read(std::string_view from)
{
    constexpr std::size_t kMostCertificates = 32;
    Der info(from);

    if (info.take(Der::kOid) != kSignedData)
    {
        return std::nullopt;
    }

    Der data = info.in(Der::tagged(0)).in(Der::kSequence);
    data.take(Der::kInteger);
    data.take(Der::kSet);
    Der inner = data.in(Der::kSequence);
    Cms cms;
    cms.m_type = inner.take(Der::kOid);
    cms.m_content = inner.in(Der::tagged(0)).any();
    Chain certificates;

    if (data.at(Der::tagged(0)))
    {
        for (Der set = data.in(Der::tagged(0)); set.at(Der::kSequence) && certificates.size() < kMostCertificates;)
        {
            certificates.push_back(set.whole(Der::kSequence));
        }
    }

    if (data.at(Der::tagged(1)))
    {
        data.take(Der::tagged(1));
    }

    Der signers = data.in(Der::kSet), signer = signers.in(Der::kSequence);
    if (signers.more() || signer.bad() || cms.m_content.empty() || !cms.readSigner(signer, certificates))
    {
        return std::nullopt;
    }

    return cms;
}

bool Cms::readSigner(Der signer, const Chain& certificates)
{
    signer.take(Der::kInteger);
    Der who = signer.in(Der::kSequence);
    const std::string_view issuer = who.whole(Der::kSequence), serial = who.take(Der::kInteger);
    m_digest = signer.in(Der::kSequence).take(Der::kOid);
    const std::string_view attributes = signer.whole(Der::tagged(0));
    signer.take(Der::kSequence);
    m_signature = signer.take(Der::kOctets);

    if (signer.at(Der::tagged(1)))
    {
        m_unsigned = signer.take(Der::tagged(1));
    }

    if (signer.bad() || attributes.empty())
    {
        return false;
    }

    m_signed = Der(attributes).take(Der::tagged(0));
    m_signedHead = std::string(attributes.substr(0, attributes.size() - m_signed.size()));
    m_signedHead[0] = char(Der::kSet); // it is signed as the set it is

    for (const std::string_view one : certificates)
    {
        mbedtls_x509_crt c;
        mbedtls_x509_crt_init(&c);
        const bool known = mbedtls_x509_crt_parse_der_nocopy(&c, bytes(one), one.size()) == 0;
        const auto is = [](const mbedtls_x509_buf& b, std::string_view s)
        {
            return std::string_view(reinterpret_cast<const char*>(b.p), b.len) == s;
        };

        const bool signers = known && m_chain.empty() && is(c.issuer_raw, issuer) && is(c.serial, serial);
        mbedtls_x509_crt_free(&c);

        if (signers)
        {
            m_chain.push_back(one);
        }
    }

    if (m_chain.empty())
    {
        return false;
    }

    for (const std::string_view one : certificates)
    {
        if (one.data() != m_chain[0].data())
        {
            m_chain.push_back(one);
        }
    }

    return true;
}

std::vector<std::string_view> Cms::values(std::string_view attributes, std::string_view oid)
{
    std::vector<std::string_view> found;

    for (Der all(attributes); all.more();)
    {
        Der one = all.in(Der::kSequence);

        if (one.take(Der::kOid) != oid)
        {
            continue;
        }

        for (Der set = one.in(Der::kSet); set.more();)
        {
            const std::string_view v = set.any();
            if (!set.bad())
            {
                found.push_back(v);
            }
        }
    }

    return found;
}

mbedtls_md_type_t Cms::strong(std::string_view algorithm)
{
    const mbedtls_asn1_buf oid{ MBEDTLS_ASN1_OID, algorithm.size(), const_cast<unsigned char*>(bytes(algorithm)) };
    mbedtls_md_type_t md = MBEDTLS_MD_NONE;

    if (algorithm.empty() || mbedtls_oid_get_md_alg(&oid, &md) != 0)
    {
        return MBEDTLS_MD_NONE;
    }

    return md == MBEDTLS_MD_SHA256 || md == MBEDTLS_MD_SHA384 || md == MBEDTLS_MD_SHA512 ? md : MBEDTLS_MD_NONE;
}

std::string Cms::hash(mbedtls_md_type_t with, std::string_view first, std::string_view second)
{
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(with);

    if (!info)
    {
        return {};
    }

    std::string out(mbedtls_md_get_size(info), '\0');
    mbedtls_md_context_t md;
    mbedtls_md_init(&md);
    const bool ok = mbedtls_md_setup(&md, info, 0) == 0 && mbedtls_md_starts(&md) == 0 &&
                    mbedtls_md_update(&md, bytes(first), first.size()) == 0 &&
                    mbedtls_md_update(&md, bytes(second), second.size()) == 0 &&
                    mbedtls_md_finish(&md, reinterpret_cast<unsigned char*>(out.data())) == 0;
    mbedtls_md_free(&md);
    return ok ? out : std::string();
}

bool Cms::holds() const
{
    const mbedtls_md_type_t md = strong(m_digest);
    const auto types = values(m_signed, kContentType), digests = values(m_signed, kMessageDigest);

    if (md == MBEDTLS_MD_NONE || types.size() != 1 || digests.size() != 1 || types[0] != m_type)
    {
        return false;
    }

    if (const std::string content = hash(md, m_content); content.empty() || digests[0] != content)
    {
        return false;
    }

    const std::string signedHash = hash(md, m_signedHead, m_signed);
    mbedtls_x509_crt c;
    mbedtls_x509_crt_init(&c);
    const bool good =
        mbedtls_x509_crt_parse_der_nocopy(&c, bytes(m_chain[0]), m_chain[0].size()) == 0 &&
        mbedtls_pk_verify(&c.pk, md, bytes(signedHash), signedHash.size(), bytes(m_signature), m_signature.size()) == 0;
    mbedtls_x509_crt_free(&c);
    return good;
}

} // namespace updraft::legacy
