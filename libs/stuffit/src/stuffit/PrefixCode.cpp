#include "PrefixCode.h"

namespace updraft::legacy::stuffit
{

bool PrefixCode::add(std::uint32_t code, int length, int symbol)
{
    std::size_t at = 0;
    for (int bit = length - 1; bit >= 0; --bit)
    {
        std::int32_t& next = m_nodes[at].next[code >> bit & 1];

        if (next < 0 || (bit == 0 && next != 0))
        {
            return false; // another code is in the way
        }

        if (bit == 0)
        {
            next = -1 - symbol;
            return true;
        }

        if (next == 0)
        {
            next = std::int32_t(m_nodes.size());
            at = m_nodes.size();
            m_nodes.emplace_back(); // `next` is gone after this
        }
        else
        {
            at = std::size_t(next);
        }
    }

    return false;
}

bool PrefixCode::build(const std::int8_t* lengths, int count)
{
    constexpr int kLongest = 31;
    std::uint64_t code = 0;
    for (int length = 1; length <= kLongest; ++length, code <<= 1)
    {
        if (!addAll(lengths, count, length, &code))
        {
            return false;
        }
    }

    return true;
}

bool PrefixCode::addAll(const std::int8_t* lengths, int count, int length, std::uint64_t* code)
{
    for (int i = 0; i < count; ++i)
    {
        if (lengths[i] != length)
        {
            continue;
        }

        if (*code >> length != 0 || !add(std::uint32_t(*code), length, i))
        {
            return false;
        }

        ++*code;
    }

    return true;
}

} // namespace updraft::legacy::stuffit
