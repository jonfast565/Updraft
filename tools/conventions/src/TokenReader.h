#pragma once
#include "Token.h"

#include <string>
#include <vector>

namespace conventions {

// Splits a source file with Clang's own lexer, before any preprocessing: code for every platform is seen alike.
class TokenReader {
public:
    static std::vector<Token> read(const std::string &text);
};

} // namespace conventions
