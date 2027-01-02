#include "End.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <mutex>

using namespace updraft;

std::ptrdiff_t End::read(char* to, std::size_t max)
{
    std::unique_lock guard(m_pipe->lock);
    auto& in = m_pipe->bytes[m_side];

    const auto fetch = [&]
    {
        return !in.empty() || m_pipe->closed;
    };

    m_pipe->changed.wait(guard, fetch);

    const std::size_t n = std::min({ max, in.size(), std::size_t(1000) });

    std::copy_n(in.begin(), n, to);
    in.erase(in.begin(), in.begin() + std::ptrdiff_t(n));
    return std::ptrdiff_t(n);
}

bool End::write(const char* from, std::size_t count)
{
    const std::lock_guard guard(m_pipe->lock);

    if (m_pipe->closed)
    {
        return false;
    }

    auto& out = m_pipe->bytes[1 - m_side];

    out.insert(out.end(), from, from + count);
    m_pipe->changed.notify_all();
    return true;
}
