// +--------------------------------------------------------------------------------------------------+
// | File:        LzwWords.h                                                                          |
// | Description: The words Lzw has seen: each is an earlier word and one more byte.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ForkWriter.h"

#include <vector>

namespace updraft::legacy::stuffit
{

// The words Lzw has seen: each is an earlier word and one more byte.
class LzwWords
{
public:
    static constexpr int kClear = 256;
    static constexpr int kFirst = 257;
    static constexpr int kFewestBits = 9;
    static constexpr int kMostBits = 14;

    LzwWords()
        : m_before(1 << kMostBits),
          m_last(1 << kMostBits)
    {}

    int bits() const { return m_bits; }

    void clear()
    {
        m_count = kFirst;
        m_bits = kFewestBits;
        m_previous = -1;
    }

    // Writes the word `code` stands for and learns the next one. False: there is no such word yet.
    bool take(int code, ForkWriter& out);

private:
    void learn();

    std::vector<std::uint16_t> m_before;
    std::vector<unsigned char> m_last;
    std::vector<unsigned char> m_word;
    int m_count = kFirst;
    int m_bits = kFewestBits;
    int m_previous = -1;
    unsigned char m_first = 0;
};

} // namespace updraft::legacy::stuffit
