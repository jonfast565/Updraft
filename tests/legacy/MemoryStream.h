// +--------------------------------------------------------------------------------------------------+
// | File:        MemoryStream.h                                                                      |
// | Description: A read-only stream over bytes in memory that never hands them over all at once.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <algorithm>
#include <string>

namespace updraft::test
{

class MemoryStream : public legacy::Stream
{
public:
    explicit MemoryStream(std::string bytes)
        : m_bytes(std::move(bytes))
    {}

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        const std::size_t n = std::min({ max, m_bytes.size() - m_at, std::size_t(1000) }); // never all at once

        std::copy_n(m_bytes.data() + m_at, n, to);
        m_at += n;
        return std::ptrdiff_t(n);
    }

    bool write(const char*, std::size_t) override { return false; }

    bool finish() override { return true; }

private:
    std::string m_bytes;
    std::size_t m_at = 0;
};

} // namespace updraft::test
