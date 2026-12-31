// +--------------------------------------------------------------------------------------------------+
// | File:        Forward.h                                                                           |
// | Description: Reads a file from front to back, keeping count.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <algorithm>
#include <memory>
#include <vector>
#include <Processes.h>
#include <cstdint>
#include <string>

namespace updraft::macos9
{

// Reads a file from front to back, keeping count.
class Forward
{
public:
    explicit Forward(std::unique_ptr<legacy::Stream> in)
        : m_in(std::move(in)),
          m_block(32 * 1024)
    {}

    // The next `count` bytes to `out`, or past them when it is null.
    bool pass(std::int64_t count, legacy::Stream* out);

    bool part(std::uint32_t at, std::uint32_t size, legacy::Stream* out)
    {
        return out && pass(std::int64_t(at) - m_at, nullptr) && pass(size, out) && out->finish();
    }

    std::string first(std::size_t count)
    {
        std::string text(count, '\0');
        const std::ptrdiff_t n = m_in ? m_in->read(text.data(), count) : -1;

        text.resize(std::size_t(std::max<std::ptrdiff_t>(n, 0)));
        m_at = std::int64_t(text.size());
        return text;
    }

private:
    std::unique_ptr<legacy::Stream> m_in;
    std::vector<char> m_block;
    std::int64_t m_at = 0;
};

} // namespace updraft::macos9
