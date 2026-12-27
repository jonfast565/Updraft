#pragma once

namespace conventions {

// Directive: a whole preprocessor line, with its continuation lines.
enum class TokenKind { Word, Number, Text, Symbol, Comment, Directive };

} // namespace conventions
