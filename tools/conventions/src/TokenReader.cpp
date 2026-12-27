#include "TokenReader.h"

#include "clang/Basic/LangOptions.h"
#include "clang/Format/Format.h"
#include "clang/Lex/Lexer.h"

namespace conventions {

namespace {

TokenKind kindOf(const clang::Token &token)
{
    if (token.is(clang::tok::comment)) {
        return TokenKind::Comment;
    }
    if (token.is(clang::tok::raw_identifier)) {
        return TokenKind::Word;
    }
    if (token.is(clang::tok::numeric_constant)) {
        return TokenKind::Number;
    }
    return token.isLiteral() ? TokenKind::Text : TokenKind::Symbol;
}

} // namespace

std::vector<Token> TokenReader::read(const std::string &text)
{
    static const clang::LangOptions options = clang::format::getFormattingLangOpts(clang::format::getLLVMStyle());
    const char *start = text.c_str();
    clang::Lexer lexer(clang::SourceLocation(), options, start, start, start + text.size());
    lexer.SetCommentRetentionState(true);

    std::vector<Token> tokens;
    bool inDirective = false;
    clang::Token raw;
    for (lexer.LexFromRawLexer(raw); raw.isNot(clang::tok::eof); lexer.LexFromRawLexer(raw)) {
        const std::size_t end = std::size_t(lexer.getBufferLocation() - start);
        const std::size_t begin = end - raw.getLength();
        if (raw.isAtStartOfLine()) {
            inDirective = raw.is(clang::tok::hash);
        } else if (inDirective) {
            Token &line = tokens.back();
            line.text = std::string_view(text).substr(line.begin, end - line.begin);
            continue;
        }
        const TokenKind kind = inDirective ? TokenKind::Directive : kindOf(raw);
        tokens.push_back({kind, std::string_view(text).substr(begin, end - begin), begin, raw.isAtStartOfLine()});
    }
    return tokens;
}

} // namespace conventions
