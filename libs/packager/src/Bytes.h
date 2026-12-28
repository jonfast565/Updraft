// +--------------------------------------------------------------------------------------------------+
// | File:        Bytes.h                                                                             |
// | Description: Reads numbers out of a file nobody checked, where anything past its end reads as    |
// |              nothing.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Numbers read out of a file nobody checked: anything past its end reads as nothing.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace updraft::packager
{

class Bytes
{
public:
    explicit Bytes(std::string_view data, bool big = false)
        : m_data(data),
          m_big(big)
    {}

    std::optional<std::uint32_t> u16(std::uint64_t at) const { return number(at, 2); }

    std::optional<std::uint32_t> u32(std::uint64_t at) const { return number(at, 4); }

    std::string_view part(std::uint64_t at, std::uint64_t size) const // as much of it as there is
    {
        return at >= m_data.size()
                   ? std::string_view()
                   : m_data.substr(std::size_t(at), std::size_t(size < m_data.size() ? size : m_data.size()));
    }

    bool has(std::uint64_t at, std::string_view what) const { return part(at, what.size()) == what; }

private:
    std::optional<std::uint32_t> number(std::uint64_t at, unsigned size) const
    {
        if (at > m_data.size() || m_data.size() - at < size)
        {
            return std::nullopt;
        }

        std::uint32_t n = 0;

        for (unsigned i = 0; i < size; ++i)
        {
            const auto b = static_cast<unsigned char>(m_data[std::size_t(at) + (m_big ? i : size - 1 - i)]);

            n = n << 8 | b;
        }

        return n;
    }

    std::string_view m_data;
    bool m_big;
};

} // namespace updraft::packager
