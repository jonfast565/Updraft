#include "Words.h"

#include "TokenReader.h"

#include <algorithm>
#include <cctype>

namespace conventions {

namespace {

bool isAny(const Token &token, std::initializer_list<std::string_view> all)
{
    return std::find(all.begin(), all.end(), token.text) != all.end();
}

// Whether the name here is the one of a new parameter or variable.
bool isDeclared(const std::vector<Token> &tokens, std::size_t at)
{
    if (at == 0 || at + 1 >= tokens.size()) {
        return false;
    }
    const Token &before = tokens[at - 1];
    if (!isAny(tokens[at + 1], {",", ")", "=", ";", "{", "[", ":", "("})) {
        return false;
    }
    if (before.isWord()) {
        return !isAny(before, {"return", "case", "else", "throw", "new", "delete", "co_return", "co_await", "co_yield",
                               "goto", "sizeof", "typename", "do", "not", "and", "or", "in"});
    }
    const std::string_view name = tokens[at].text;
    const bool isConstant = name.size() > 1 && name[0] == 'k' && std::isupper(static_cast<unsigned char>(name[1]));
    if (before.is("*") || before.is("&")) { // "char *name", but not "f(x, &name)"
        const bool hasType = at > 1 && (tokens[at - 2].isWord() || tokens[at - 2].is(">") || tokens[at - 2].is("*"));
        return hasType && !tokens[at - 2].is("return") && !isConstant && !tokens[at + 1].is("(");
    }
    return !isConstant && !tokens[at + 1].is("(") && before.is(">");
}

bool isMember(const std::vector<Token> &tokens, std::size_t at)
{
    if (at == 0) {
        return false;
    }
    const bool isOfObject = tokens[at - 1].is(".") || tokens[at - 1].is("->");
    const bool isClass = at + 1 < tokens.size() && tokens[at + 1].is("::"); // m.Machine::needsTwo
    return tokens[at - 1].is("::") || (isOfObject && !isClass);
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

std::string Words::replacedUnlessLocal(const std::string &code, bool isType, const Change &change)
{
    // Which member of the type each name is in, and the names that are declared there.
    const std::vector<Token> tokens = TokenReader::read(code);
    std::vector<std::size_t> parts;
    std::set<std::pair<std::size_t, std::string_view>> locals;
    int depth = 0;
    std::size_t part = 0;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        parts.push_back(part);
        depth += tokens[i].is("{") ? 1 : tokens[i].is("}") ? -1 : 0;
        if (isType && depth == 1 && isAny(tokens[i], {"{", "}", ";"})) {
            ++part;
        }
        if (tokens[i].isWord() && isDeclared(tokens, i)) {
            locals.emplace(parts.back(), tokens[i].text);
        }
    }
    std::string out;
    std::size_t done = 0;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (!tokens[i].isWord() || isMember(tokens, i) || locals.count({parts[i], tokens[i].text})) {
            continue;
        }
        const std::string_view next = i + 1 < tokens.size() ? tokens[i + 1].text : std::string_view();
        out += code.substr(done, tokens[i].begin - done) + change(tokens[i].text, next);
        done = tokens[i].end();
    }
    return out + code.substr(done);
}

bool Words::isLocal(const std::string &code, const std::string &name)
{
    const std::vector<Token> tokens = TokenReader::read(code);
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (tokens[i].isWord() && tokens[i].text == name && isDeclared(tokens, i)) {
            return true;
        }
    }
    return false;
}

bool Words::isQualified(const std::string &code, const std::vector<std::string> &spaces, const std::string &name)
{
    return requalified(code, spaces, name, "") != code;
}

// Whether the name stands before "type::"
bool Words::isBefore(const std::string &code, const std::string &name, const std::string &type)
{
    const std::vector<Token> tokens = TokenReader::read(code);
    for (std::size_t i = 0; i + 1 < tokens.size() && !(tokens[i].text == type && tokens[i + 1].is("::")); ++i) {
        if (tokens[i].isWord() && tokens[i].text == name && !isMember(tokens, i)) {
            return true;
        }
    }
    return false;
}

std::string Words::requalified(const std::string &code, const std::vector<std::string> &spaces,
                               const std::string &name, const std::string &owner)
{
    const std::vector<Token> tokens = TokenReader::read(code);
    std::string out;
    std::size_t done = 0;
    for (std::size_t i = 2; i < tokens.size(); ++i) {
        std::size_t first = i;
        while (tokens[i].text == name && first > 1 && tokens[first - 1].is("::") &&
               std::find(spaces.begin(), spaces.end(), tokens[first - 2].text) != spaces.end()) {
            first -= 2;
        }
        if (first != i) {
            out += code.substr(done, tokens[first].begin - done) + owner + "::" + name;
            done = tokens[i].end();
        }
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

bool Words::hasLiterals(const std::string &code)
{
    static const std::set<std::string_view> suffixes = {"h", "min", "s", "ms", "us", "ns", "d", "y", "sv", "i"};
    for (const Token &token : TokenReader::read(code)) {
        if (token.kind != TokenKind::Number && token.kind != TokenKind::Text) {
            continue;
        }
        const std::size_t last = token.text.find_last_not_of("abcdefghijklmnopqrstuvwxyz");
        const bool isHex = token.kind == TokenKind::Number && token.text.starts_with("0x");
        if (!isHex && last != std::string_view::npos && suffixes.count(token.text.substr(last + 1))) {
            return true;
        }
    }
    return false;
}

bool Words::callsSystem(const std::string &code)
{
    const std::vector<Token> tokens = TokenReader::read(code);
    for (std::size_t i = 1; i + 1 < tokens.size(); ++i) {
        const bool isGlobal = tokens[i].is("::") && !tokens[i - 1].isWord() && !tokens[i - 1].is(">") && tokens[i + 1].isWord();
        const bool isSocket = tokens[i].isWord() && (tokens[i].text.starts_with("AF_") || tokens[i].text.starts_with("SOCK_") ||
                                                     tokens[i].text.starts_with("sockaddr"));
        if (isSocket || (isGlobal && std::islower(static_cast<unsigned char>(tokens[i + 1].text[0])))) {
            return true;
        }
    }
    return false;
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
