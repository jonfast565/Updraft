#pragma once
#include <cstddef>

namespace conventions {

// Where a statement is among the tokens.
struct Statement {
    std::size_t begin = 0;
    std::size_t last = 0;
    bool isFirst = false; // in its block or behind a label
};

} // namespace conventions
