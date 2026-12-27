// +--------------------------------------------------------------------------------------------------+
// | File:        CodeReader.h                                                                        |
// | Description: Reads the prefix codes of StuffIt's method 13, ready-made or packed in the data.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Codes.h"
#include "Method13Tables.h"
#include "PackedFork.h"
#include "PrefixCode.h"

namespace updraft::legacy::stuffit
{

class CodeReader
{
    using Tables = Method13Tables;

public:
    explicit CodeReader(PackedFork& in)
        : m_in(in)
    {}

    bool read(Codes* codes);

private:
    static std::uint32_t reversed(std::uint32_t code, int length);

    static bool ready(int set, Codes* codes);

    // A code's lengths, themselves packed: a length, a step up or down, or the last one again.
    bool packed(int count, PrefixCode* code);

    PackedFork& m_in;
    PrefixCode m_meta;
};

} // namespace updraft::legacy::stuffit
