// +--------------------------------------------------------------------------------------------------+
// | File:        Bytes.h                                                                             |
// | Description: Numbers out of bytes nobody has checked: past the end, `ok` goes false and stays    |
// |              so.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace updraft::boot_net
{

// Numbers out of bytes nobody has checked: past the end, `ok` goes false and stays so.
class Bytes
{
public:
    explicit Bytes(std::string_view data)
        : m_data(data)
    {}

    std::uint64_t number(std::size_t at, int size, bool big);

    std::uint32_t little(std::size_t at) { return std::uint32_t(number(at, 4, false)); }

    std::uint32_t big(std::size_t at) { return std::uint32_t(number(at, 4, true)); }

    std::string_view piece(std::uint64_t at, std::uint64_t size);

    bool ok = true;

private:
    std::string_view m_data;
};

} // namespace updraft::boot_net
