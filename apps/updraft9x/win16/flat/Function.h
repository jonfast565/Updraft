// +--------------------------------------------------------------------------------------------------+
// | File:        Function.h                                                                          |
// | Description: One function of Windows, found the first time it is called.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../boot.h"
#include "Arg.h"

#include <cstddef>

namespace updraft::win16
{

// One function of Windows, found the first time it is called.
class Function
{
public:
    constexpr Function(const char* module, const char* name)
        : m_module(module),
          m_name(name)
    {}

    template <typename... A>
    std::uint32_t operator()(A... args) const
    {
        const Arg all[sizeof...(A) + 1] = { args... };

        return go(all, sizeof...(A));
    }

    bool there() const { return find() != 0; }

private:
    std::uint32_t find() const;
    std::uint32_t go(const Arg* args, std::size_t count) const;

    const char* m_module;
    const char* m_name;
    mutable std::uint32_t m_at = 0;
};

} // namespace updraft::win16
