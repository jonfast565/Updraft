// +--------------------------------------------------------------------------------------------------+
// | File:        ByteWriter.h                                                                        |
// | Description: Messages inside the sealed records: a kind, then numbers in little-endian and texts |
// |              behind their length.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::sealed
{

// Messages inside the sealed records: a kind, then numbers in little-endian and texts behind their length.
class ByteWriter
{
public:
    explicit ByteWriter(std::uint8_t kind) { u8(kind); }

    ByteWriter& u8(std::uint8_t v) { return num(v); }

    ByteWriter& u16(std::uint16_t v) { return num(v); }

    ByteWriter& u32(std::uint32_t v) { return num(v); }

    ByteWriter& u64(std::uint64_t v) { return num(v); }

    ByteWriter& text(std::string_view s) { return u32(std::uint32_t(s.size())).raw(s); }

    ByteWriter& raw(std::string_view s)
    {
        m_out.append(s);
        return *this;
    }

    std::string take() { return std::move(m_out); }

private:
    template <class T>
    ByteWriter& num(T v)
    {
        for (std::size_t i = 0; i < sizeof(T); ++i)
        {
            m_out += char(std::uint64_t(v) >> (8 * i));
        }

        return *this;
    }

    std::string m_out;
};

} // namespace updraft::sealed
