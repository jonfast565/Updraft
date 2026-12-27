// +--------------------------------------------------------------------------------------------------+
// | File:        Macro.h                                                                             |
// | Description: A preprocessor macro: its parameters and the lines of its body.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::uds
{

struct Macro
{
    using U16 = std::u16string;

    std::vector<U16> params;

    struct L
    {
        U16 text;
        int file;
        int line;
    };

    std::vector<L> body;
};

} // namespace updraft::uds
