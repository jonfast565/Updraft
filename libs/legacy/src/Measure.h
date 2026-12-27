// +--------------------------------------------------------------------------------------------------+
// | File:        Measure.h                                                                           |
// | Description: Size and SHA-256 as the bytes go by.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"

#include <cstdio>

namespace updraft::legacy
{

// Size and SHA-256 as the bytes go by.
class Measure
{
public:
    explicit Measure(std::int64_t expected)
        : m_expected(expected)
    {}

    bool add(std::string_view bytes) // false once there are too many
    {
        m_total += std::int64_t(bytes.size());
        m_hash.add(bytes);
        return m_total <= m_expected;
    }

    bool is(const std::string& sha256)
    {
        return m_total == m_expected && base::Crypto::toHex(m_hash.finish()) == sha256;
    }

private:
    std::int64_t m_expected;
    std::int64_t m_total = 0;
    base::Sha256 m_hash;
};

} // namespace updraft::legacy
