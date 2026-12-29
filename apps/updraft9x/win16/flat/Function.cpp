#include "Function.h"

#include "Arg.h"
#include "Near.h"

#include <cstring>

namespace updraft::win16
{

std::uint32_t Function::find() const
{
    if (!m_at)
    {
        const std::uint32_t module = Near::module(m_module);
        const Arg args[] = { W(module), P(m_name) };

        m_at = module ? Near::call(Near::boot().getProc, args, 2) : 0;
    }

    return m_at;
}

std::uint32_t Function::go(const Arg* args, std::size_t count) const
{
    if (!find())
    {
        Near::trace(m_name, 0xdead);
        return 0;
    }

    return Near::call(m_at, args, count);
}

} // namespace updraft::win16
