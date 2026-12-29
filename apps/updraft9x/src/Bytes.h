// +--------------------------------------------------------------------------------------------------+
// | File:        Bytes.h                                                                             |
// | Description: The file, which is a row of parts with fixed places.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <initializer_list>
#include <string>
#include <string_view>

namespace updraft::win9x
{

// The file, which is a row of parts with fixed places.
class Bytes
{
public:
    explicit Bytes(std::size_t size)
        : m_all(size, '\0')
    {}

    void put(std::size_t at, std::string_view text) { m_all.replace(at, text.size(), text); }

    void numbers(std::size_t at, std::initializer_list<unsigned> all)
    {
        for (const unsigned n : all)
        {
            m_all[at++] = char(n & 255);
            m_all[at++] = char(n >> 8);
        }
    }

    // The head of a part: where the next one begins, and where its own data are.
    void part(std::size_t at, std::string_view name, unsigned next, unsigned data, unsigned size)
    {
        put(at, name);
        numbers(at + 16, { next, data, size });
    }

    std::string take() { return std::move(m_all); }

private:
    std::string m_all;
};

} // namespace updraft::win9x
