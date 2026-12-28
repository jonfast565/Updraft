#include "Der.h"

#include "CmsBytes.h"

#include <mbedtls/asn1.h>
#include <mbedtls/oid.h>

namespace updraft::legacy
{

std::string_view Der::whole(int tag)
{
    const std::string_view before = m_left;
    const std::string_view inner = take(tag);

    return m_bad ? std::string_view() : before.substr(0, std::size_t(inner.data() + inner.size() - before.data()));
}

std::string_view Der::any()
{
    return take(more() ? static_cast<unsigned char>(m_left[0]) : -1);
}

std::string_view Der::take(int tag)
{
    unsigned char* p = const_cast<unsigned char*>(CmsBytes::bytes(m_left)); // only read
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

} // namespace updraft::legacy
