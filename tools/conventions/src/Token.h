#pragma once
#include "TokenKind.h"

#include <cstddef>
#include <string_view>

namespace conventions {

// A piece of a source file. It points into the file's text, which has to outlive it.
struct Token {
    TokenKind kind = TokenKind::Symbol;
    std::string_view text;
    std::size_t begin = 0;
    bool startsLine = false;

    std::size_t end() const { return begin + text.size(); }
    bool is(std::string_view other) const { return text == other && kind != TokenKind::Comment; }
    bool isWord() const { return kind == TokenKind::Word; }
    bool isCode() const { return kind != TokenKind::Comment && kind != TokenKind::Directive; }
};

} // namespace conventions
