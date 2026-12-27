#include "Words.h"

#include "TokenReader.h"

#include <algorithm>

namespace conventions {

namespace {

bool isMember(const std::vector<Token> &tokens, std::size_t at)
{
    return at > 0 && (tokens[at - 1].is(".") || tokens[at - 1].is("->") || tokens[at - 1].is("::"));
}

} // namespace

std::set<std::string> Words::used(const std::string &code)
{
    std::set<std::string> words;
    const std::vector<Token> tokens = TokenReader::read(code);
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const Token &token = tokens[i];
        if (token.isWord() && !(i > 0 && (tokens[i - 1].is(".") || tokens[i - 1].is("->")))) {
            const bool standard = i > 1 && tokens[i - 1].is("::") && tokens[i - 2].is("std");
            if (!standard) {
                words.emplace(token.text);
            }
        }
        if (token.kind == TokenKind::Directive && token.text.find("include") == std::string_view::npos) {
            words.merge(used(" " + std::string(token.text.substr(1))));
        }
    }
    return words;
}

std::set<std::string> Words::standard(const std::string &code)
{
    std::set<std::string> words;
    const std::vector<Token> tokens = TokenReader::read(code);
    for (std::size_t i = 2; i < tokens.size(); ++i) {
        if (tokens[i].isWord() && tokens[i - 1].is("::") && tokens[i - 2].is("std")) {
            words.emplace(tokens[i].text);
        }
    }
    for (const Token &token : tokens) {
        if (token.kind == TokenKind::Directive && token.text.find("include") == std::string_view::npos) {
            words.merge(standard(" " + std::string(token.text.substr(1))));
        }
    }
    return words;
}

std::string Words::replaced(const std::string &code, const Change &change)
{
    const std::vector<Token> tokens = TokenReader::read(code);
    std::string out;
    std::size_t done = 0;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (!tokens[i].isWord() || isMember(tokens, i)) {
            continue;
        }
        const std::string_view next = i + 1 < tokens.size() ? tokens[i + 1].text : std::string_view();
        out += code.substr(done, tokens[i].begin - done) + change(tokens[i].text, next);
        done = tokens[i].end();
    }
    return out + code.substr(done);
}

std::set<std::string> Words::members(const std::string &type)
{
    std::set<std::string> names;
    int depth = 0;
    const std::vector<Token> tokens = TokenReader::read(type);
    for (std::size_t i = 1; i + 1 < tokens.size(); ++i) {
        const Token &token = tokens[i];
        depth += token.is("{") || token.is("(") ? 1 : token.is("}") || token.is(")") ? -1 : 0;
        const Token &before = tokens[i - 1];
        const Token &next = tokens[i + 1];
        const bool declares = before.isWord() || before.is("*") || before.is("&") || before.is(">") || before.is(",");
        const bool ends = next.is("(") || next.is(";") || next.is("=") || next.is("{") || next.is(",") || next.is("[");
        if (depth == 1 && token.isWord() && declares && ends) {
            names.emplace(token.text);
        }
    }
    return names;
}

bool Words::isKeyword(std::string_view word)
{
    static const std::set<std::string_view> all = {
        "alignas",  "auto",     "bool",     "char",     "char16_t", "char32_t", "char8_t",  "class",    "const",
        "constexpr", "decltype", "double",   "enum",     "explicit", "extern",   "false",    "float",    "inline",
        "int",      "long",     "noexcept", "nullptr",  "operator", "return",   "short",    "signed",   "static",
        "struct",   "template", "true",     "typename", "union",    "unsigned", "void",     "volatile", "wchar_t",
        "std",      "consteval", "maybe_unused", "nodiscard"};
    return all.count(word) > 0;
}

} // namespace conventions
