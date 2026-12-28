// +--------------------------------------------------------------------------------------------------+
// | File:        Der.h                                                                               |
// | Description: Reads DER, one value after the other.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string_view>
#include <mbedtls/md.h>
#include <mbedtls/x509_crt.h>

namespace updraft::legacy
{

// Reads DER, one value after the other. After anything unexpected it is at its end and `bad`.
class Der
{
public:
    explicit Der(std::string_view bytes)
        : m_left(bytes)
    {}

    static constexpr int kInteger = 2;
    static constexpr int kOctets = 4;
    static constexpr int kOid = 6;
    static constexpr int kTime = 24;
    static constexpr int kSequence = 0x30;
    static constexpr int kSet = 0x31;

    static constexpr int tagged(int n, bool made = true) { return (made ? 0xA0 : 0x80) | n; }

    bool more() const { return !m_left.empty(); }

    bool bad() const { return m_bad; }

    bool at(int tag) const { return more() && static_cast<unsigned char>(m_left[0]) == tag; }

    std::string_view take(int tag);  // what is in the next value, which must have this tag
    std::string_view any();          // the same for whatever comes
    std::string_view whole(int tag); // with its tag and length

    Der in(int tag)
    {
        const auto inner = take(tag);
        Der bytes(inner);
        bytes.m_bad = m_bad;

        return bytes;
    }

private:
    std::string_view m_left;
    bool m_bad = false;
};

} // namespace updraft::legacy
