#pragma once
#include "updraft/base/Text.h"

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

// Reads in order; the first failure sticks, and done() is true only when every byte was used.
class ByteReader
{
public:
    explicit ByteReader(std::string_view s)
        : m_s(s)
    {}

    template <class T>
    T num()
    {
        if (m_s.size() < sizeof(T))
        {
            m_ok = false;
            return 0;
        }

        std::uint64_t v = 0;

        for (std::size_t i = 0; i < sizeof(T); ++i)
        {
            v |= std::uint64_t(static_cast<unsigned char>(m_s[i])) << (8 * i);
        }

        m_s.remove_prefix(sizeof(T));
        return T(v);
    }

    int u8(int max)
    {
        const int v = num<std::uint8_t>();
        check(v <= max);
        return v;
    }

    bool flag() { return u8(1) == 1; }

    std::string text(std::size_t max)
    {
        const std::uint32_t n = num<std::uint32_t>();
        check(n <= max && n <= m_s.size());

        if (!m_ok)
        {
            return {};
        }

        std::string out(m_s.substr(0, n));
        m_s.remove_prefix(n);
        check(base::Text::sanitizeUtf8(out) == out);
        return out;
    }

    std::string_view rest()
    {
        const std::string_view r = m_s;
        m_s = {};
        return r;
    }

    void check(bool ok) { m_ok = m_ok && ok; }

    bool more() const { return m_ok && !m_s.empty(); }

    bool done() const { return m_ok && m_s.empty(); }

private:
    std::string_view m_s;
    bool m_ok = true;
};

} // namespace updraft::sealed
