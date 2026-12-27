#include "ItemParser.h"

#include "TokenReader.h"

#include <algorithm>
#include <cctype>

namespace conventions {

namespace {

bool isAny(std::string_view text, std::initializer_list<std::string_view> all)
{
    return std::find(all.begin(), all.end(), text) != all.end();
}

bool isLoud(std::string_view text)
{
    return text.size() > 2 && std::all_of(text.begin(), text.end(), [](unsigned char c) {
        return std::isupper(c) || std::isdigit(c) || c == '_';
    });
}

std::string trimmed(std::string_view text)
{
    const std::size_t begin = text.find_first_not_of(" \t\r\n");
    const std::size_t end = text.find_last_not_of(" \t\r\n");
    return begin == std::string_view::npos ? std::string() : std::string(text.substr(begin, end - begin + 1));
}

// "ifdef", "X // why" -> the word and what follows it, without a comment
std::pair<std::string, std::string> directiveParts(std::string_view line)
{
    std::string rest = trimmed(line.substr(1));
    const std::size_t space = std::min(rest.find_first_of(" \t(\"</"), rest.size());
    const std::string name = rest.substr(0, space);
    rest = rest.substr(space);
    rest = rest.substr(0, std::min(rest.find("//"), rest.find("/*")));
    return {name, trimmed(rest)};
}

} // namespace

ItemParser::ItemParser(const std::string &text) : m_text(text), m_tokens(TokenReader::read(text)) {}

std::vector<Item> ItemParser::read()
{
    readScope(false);
    if (m_problem.empty() && !m_conditions.empty()) {
        fail(m_tokens.size() - 1, "an #if without its #endif");
    }
    return std::move(m_items);
}

void ItemParser::readScope(bool nested)
{
    while (m_at < m_tokens.size() && m_problem.empty()) {
        const std::size_t code = skipComments(m_at);
        if (code == m_tokens.size()) {
            Item item;
            item.kind = ItemKind::Comment;
            const std::size_t first = m_at;
            m_at = code;
            add(std::move(item), first, code - 1);
            return;
        }
        const Token &token = m_tokens[code];
        if (token.is("}")) {
            if (!nested) {
                fail(code, "a } without its {");
            }
            return;
        }
        if (token.kind == TokenKind::Directive) {
            readDirective();
        } else if (token.is(";")) {
            m_at = code + 1;
        } else if (token.is("namespace") || (token.is("inline") && word(code + 1) == "namespace") ||
                   (token.is("extern") && code + 2 < m_tokens.size() && m_tokens[code + 1].kind == TokenKind::Text &&
                    m_tokens[code + 2].is("{"))) {
            readNamespace(code);
        } else if (token.is("@")) {
            readObjC(code);
        } else {
            readItem(code);
        }
    }
}

void ItemParser::readDirective()
{
    const std::size_t code = skipComments(m_at);
    const std::size_t first = firstAttached(code);
    if (first > m_at) {
        Item loose;
        loose.kind = ItemKind::Comment;
        add(std::move(loose), m_at, first - 1);
    }
    const auto [name, rest] = directiveParts(m_tokens[code].text);
    m_at = code + 1;
    if (isAny(name, {"if", "ifdef", "ifndef"})) {
        const std::string condition = name == "if" ? rest : (name == "ifdef" ? "defined(" : "!defined(") + rest + ")";
        m_conditions.push_back(condition);
        m_passed.push_back("!(" + condition + ")");
        return;
    }
    if (isAny(name, {"elif", "else", "endif"}) && m_conditions.empty()) {
        fail(code, "#" + name + " without its #if");
        return;
    }
    if (name == "else") {
        m_conditions.back() = m_passed.back();
        return;
    }
    if (name == "elif") {
        m_conditions.back() = m_passed.back() + " && (" + rest + ")";
        m_passed.back() += " && !(" + rest + ")";
        return;
    }
    if (name == "endif") {
        m_conditions.pop_back();
        m_passed.pop_back();
        return;
    }
    Item item;
    item.kind = ItemKind::Directive;
    item.name = name;
    add(std::move(item), first, code);
}

void ItemParser::readNamespace(std::size_t first)
{
    const std::size_t depth = m_namespaces.size();
    const std::size_t conditions = m_conditions.size();
    std::size_t at = first + (m_tokens[first].is("inline") ? 2 : 1);
    if (m_tokens[first].is("extern")) {
        m_namespaces.push_back("extern " + std::string(m_tokens[at].text));
        ++at;
    } else if (m_tokens[at].is("{")) {
        m_namespaces.push_back("");
    }
    for (; at < m_tokens.size() && !m_tokens[at].is("{"); ++at) {
        if (m_tokens[at].is("=")) { // an alias
            m_namespaces.resize(depth);
            readItem(first);
            return;
        }
        if (m_tokens[at].isWord()) {
            m_namespaces.emplace_back(m_tokens[at].text);
        }
    }
    const std::size_t comments = m_at;
    if (comments < first) {
        Item item;
        item.kind = ItemKind::Comment;
        add(std::move(item), comments, first - 1);
    }
    m_at = at + 1;
    readScope(true);
    m_at = skipComments(m_at) + 1;
    if (m_at < m_tokens.size() && m_tokens[m_at].kind == TokenKind::Comment && !m_tokens[m_at].startsLine) {
        ++m_at;
    }
    if (m_problem.empty() && m_conditions.size() != conditions) {
        fail(first, "a namespace that an #if cuts through");
    }
    m_namespaces.resize(depth);
}

void ItemParser::readObjC(std::size_t first)
{
    const std::string_view what = word(first + 1);
    std::size_t last = first + 1;
    Item item;
    item.isObjC = true;
    if (what == "class") {
        item.kind = ItemKind::Forward;
        while (last < m_tokens.size() && !m_tokens[last].is(";")) {
            ++last;
        }
    } else {
        // "@interface Question (Private)" is no type but a part of one, and stays with its methods.
        const bool isPart = first + 3 < m_tokens.size() && m_tokens[first + 3].is("(");
        item.kind = what == "implementation" || isPart ? ItemKind::Function : ItemKind::Type;
        while (last + 1 < m_tokens.size() && !(m_tokens[last].is("@") && m_tokens[last + 1].is("end"))) {
            ++last;
        }
        ++last;
    }
    if (last >= m_tokens.size()) {
        fail(first, "an @ without its @end");
        return;
    }
    item.name = std::string(word(first + 2));
    if (item.kind == ItemKind::Function) {
        item.owner = {item.name};
    }
    collectWords(item, first, last + 1);
    add(std::move(item), firstAttached(first), last);
}

void ItemParser::readItem(std::size_t first)
{
    const std::size_t comments = firstAttached(first);
    if (comments > m_at) {
        Item loose;
        loose.kind = ItemKind::Comment;
        add(std::move(loose), m_at, comments - 1);
    }
    const std::size_t end = endOfItem(first);
    if (end > m_tokens.size()) {
        fail(first, "no end to what begins here");
        return;
    }
    Item item;
    classify(item, first, end);
    collectWords(item, first, end);
    add(std::move(item), comments, withTrailingComment(end - 1));
}

void ItemParser::add(Item item, std::size_t first, std::size_t last)
{
    m_at = std::max(m_at, last + 1);
    item.namespaces = m_namespaces;
    item.conditions = m_conditions;
    item.line = lineOf(first);
    item.begin = m_tokens[first].begin;
    item.text = m_text.substr(m_tokens[first].begin, m_tokens[last].end() - m_tokens[first].begin);
    m_items.push_back(std::move(item));
}

void ItemParser::classify(Item &item, std::size_t begin, std::size_t end) const
{
    std::size_t at = begin;
    if (m_tokens[at].is("template")) {
        item.isTemplate = true;
        at = skipTemplate(at + 1);
    }
    const std::string_view head = word(at);
    if (isAny(head, {"TEST_CASE", "TEST_SUITE", "SCENARIO", "TEST_CASE_FIXTURE"})) {
        item.kind = ItemKind::TestCase;
        item.name = std::string(m_tokens[at + 2].text);
        return;
    }
    if (isAny(head, {"using", "namespace", "typedef"})) {
        const bool alias = head == "typedef" || (head == "using" && m_tokens[at + 2].is("="));
        item.kind = alias ? ItemKind::Loose : ItemKind::Using;
        // using base::Json; is about Json
        const bool isLast = head == "typedef" || (head == "using" && !alias);
        item.name = std::string(m_tokens[isLast ? end - 2 : at + 1].text);
        return;
    }
    if (isType(item, at, end)) {
        return;
    }
    std::size_t paren = 0;
    for (std::size_t i = at; i < end && !m_tokens[i].is("=") && !m_tokens[i].is("{"); ++i) {
        item.isStatic = item.isStatic || m_tokens[i].is("static");
        if (m_tokens[i].is("<") && !m_tokens[i - 1].is("operator")) {
            i = skipTemplate(i) - 1;
            continue;
        }
        if (m_tokens[i].is("operator")) {
            break;
        }
        if (!m_tokens[i].is("(")) {
            continue;
        }
        if (isAny(word(i - 1), {"__attribute__", "alignas", "decltype", "__declspec"})) {
            i = closing(i);
            continue;
        }
        paren = i;
        break;
    }
    // "operator=" and "operator{}" stop the search above
    for (std::size_t i = at; paren == 0 && i < end; ++i) {
        if (m_tokens[i].is("operator")) {
            paren = i + 1;
            while (!m_tokens[paren].is("(") || (paren == i + 1 && m_tokens[paren + 1].is(")"))) {
                ++paren;
            }
        }
    }
    const bool body = m_tokens[end - 1].is("}");
    if (paren != 0) {
        nameFunction(item, at, paren);
        item.kind = body ? ItemKind::Function : ItemKind::Loose;
        // const std::string kMachine(32, 'a'), kOther(32, 'b');
        const bool isValue = !body && item.owner.empty() && isValueName(item.name);
        item.isDeclaration = !body && !isValue;
        if (isValue) {
            nameOthers(item, paren, end);
        }
        return;
    }
    for (std::size_t i = at; i < end; ++i) {
        if (m_tokens[i].is("<")) {
            i = skipTemplate(i) - 1;
        } else if (isAny(m_tokens[i].text, {"=", "{", ";", "[", ","})) {
            item.name = i > at ? std::string(m_tokens[i - 1].text) : std::string();
            nameOthers(item, i, end);
            for (std::size_t back = i - 1; back > at + 1 && m_tokens[back - 1].is("::"); back -= 2) {
                item.owner.insert(item.owner.begin(), std::string(m_tokens[back - 2].text));
            }
            return;
        }
    }
}

// kLikeThis: a function is never called so.
bool ItemParser::isValueName(const std::string &name)
{
    return name.size() > 1 && name[0] == 'k' && std::isupper(static_cast<unsigned char>(name[1]));
}

// b and c of "int a = 1, b[2], *c;"
void ItemParser::nameOthers(Item &item, std::size_t begin, std::size_t end) const
{
    for (std::size_t i = begin; i < end; ++i) {
        if (isAny(m_tokens[i].text, {"(", "[", "{"})) {
            i = closing(i);
        } else if (m_tokens[i].is(",")) {
            while (i + 1 < end && !m_tokens[i + 1].isWord()) {
                ++i;
            }
            item.also.emplace_back(m_tokens[i + 1].text);
        }
    }
}

bool ItemParser::isType(Item &item, std::size_t begin, std::size_t end) const
{
    std::size_t at = begin;
    while (isAny(word(at), {"typedef", "static", "const", "constexpr", "inline"})) {
        ++at;
    }
    if (!isAny(word(at), {"class", "struct", "union", "enum"})) {
        return false;
    }
    item.isEnum = m_tokens[at].is("enum");
    ++at;
    if (isAny(word(at), {"class", "struct"})) {
        ++at;
    }
    const bool isOpen = item.isEnum && !m_tokens[at - 1].is("class") && !m_tokens[at - 1].is("struct");
    std::vector<std::string> names;
    for (; at < end; ++at) {
        if (m_tokens[at].is("(")) {
            if (names.empty() || !isLoud(names.back())) {
                return false;
            }
            names.pop_back();
            at = closing(at);
        } else if (m_tokens[at].is("<")) {
            at = skipTemplate(at) - 1;
        } else if (isAny(m_tokens[at].text, {"{", ":", ";"})) {
            break;
        } else if (isAny(m_tokens[at].text, {"=", "*", "&"})) {
            return false;
        } else if (m_tokens[at].isWord() && !m_tokens[at].is("final")) {
            if (at == 0 || !m_tokens[at - 1].is("::")) {
                names.clear();
            }
            names.emplace_back(m_tokens[at].text);
        }
    }
    item.kind = m_tokens[at].is(";") ? ItemKind::Forward : ItemKind::Type;
    for (std::size_t i = at + 1; isOpen && i < end; ++i) { // its values are names of their own
        const bool isValue = m_tokens[i - 1].is("{") || m_tokens[i - 1].is(",") || m_tokens[i - 1].kind == TokenKind::Comment;
        if (m_tokens[i].isWord() && isValue) {
            item.also.emplace_back(m_tokens[i].text);
        }
    }
    if (names.empty()) {
        item.kind = ItemKind::Loose; // enum { kSize = 3 };
        item.name = item.also.empty() ? std::string() : item.also.front();
        return true;
    }
    item.name = names.back();
    names.pop_back();
    item.owner = names;
    return true;
}

void ItemParser::nameFunction(Item &item, std::size_t begin, std::size_t paren) const
{
    std::size_t at = paren - 1;
    for (std::size_t back = at; back > begin && paren - back < 5; --back) {
        if (m_tokens[back].is("operator")) {
            at = back;
        }
    }
    item.name.clear();
    for (std::size_t i = at; i < paren; ++i) {
        item.name += m_tokens[i].text;
    }
    if (at > begin && m_tokens[at - 1].is("~")) {
        item.name = "~" + item.name;
        --at;
    }
    while (at > begin + 1 && m_tokens[at - 1].is("::")) {
        at -= 2;
        if (m_tokens[at].is(">")) {
            for (int depth = 1; depth > 0 && at > begin;) {
                --at;
                depth += m_tokens[at].is(">") ? 1 : m_tokens[at].is("<") ? -1 : 0;
            }
            --at;
        }
        if (!m_tokens[at].isWord()) {
            return;
        }
        item.owner.insert(item.owner.begin(), std::string(m_tokens[at].text));
    }
}

void ItemParser::collectWords(Item &item, std::size_t begin, std::size_t end) const
{
    for (std::size_t i = begin; i < end; ++i) {
        if (m_tokens[i].isWord()) {
            item.words.emplace(m_tokens[i].text);
        }
        if (m_tokens[i].kind != TokenKind::Directive) {
            continue;
        }
        const std::string line(m_tokens[i].text);
        for (const Token &token : TokenReader::read(" " + line.substr(1))) {
            if (token.isWord()) {
                item.words.emplace(token.text);
            }
        }
    }
}

std::size_t ItemParser::endOfItem(std::size_t begin) const
{
    if (isLoneMacro(begin)) {
        return closing(begin + 1) + 1;
    }
    int depth = 0;
    std::vector<int> branches;
    bool isValue = false;
    const std::size_t head = m_tokens[begin].is("template") ? skipTemplate(begin + 1) : begin;
    const bool type_ = isAny(word(head), {"typedef", "class", "struct", "union", "enum", "using"});
    for (std::size_t i = begin; i < m_tokens.size(); ++i) {
        const Token &token = m_tokens[i];
        if (token.kind == TokenKind::Directive) {
            const std::string name = directiveParts(token.text).first;
            if (name.starts_with("if")) {
                branches.push_back(depth);
            } else if (branches.empty() && (name == "else" || name == "elif" || name == "endif")) {
                return m_tokens.size() + 1;
            } else if (name == "endif") {
                branches.pop_back();
                if (branches.empty() && depth == 0 && isAny(m_tokens[i - 1].text, {";", "}"})) {
                    return i + 1;
                }
            } else if (name == "else" || name == "elif") {
                depth = branches.back();
            }
            continue;
        }
        if (!token.isCode()) {
            continue;
        }
        if (isAny(token.text, {"(", "[", "{"}) && token.kind == TokenKind::Symbol) {
            ++depth;
        } else if (isAny(token.text, {")", "]", "}"}) && token.kind == TokenKind::Symbol) {
            --depth;
        }
        if (depth < 0) {
            return m_tokens.size() + 1;
        }
        if (depth > 0 || !branches.empty()) {
            continue;
        }
        if (token.is(";")) {
            return i + 1;
        }
        isValue = isValue || (i > head && token.is("=") && !m_tokens[i - 1].is("operator"));
        if (!token.is("}") || isValue) {
            continue;
        }
        const std::size_t next = skipComments(i + 1);
        if (next < m_tokens.size() && isAny(m_tokens[next].text, {";", ",", "{", "catch", "("})) {
            continue;
        }
        if (!type_ || next == m_tokens.size()) {
            return i + 1;
        }
        // "struct A { } a;" and "struct A f() { }"
        for (std::size_t j = begin; j < i; ++j) {
            if (m_tokens[j].is("(") || m_tokens[j].is("{")) {
                if (m_tokens[j].is("(") && !isLoud(word(j - 1))) {
                    return i + 1;
                }
                break;
            }
        }
    }
    return m_tokens.size() + 1;
}

std::size_t ItemParser::closing(std::size_t open) const
{
    int depth = 0;
    for (std::size_t i = open; i < m_tokens.size(); ++i) {
        if (m_tokens[i].kind != TokenKind::Symbol) {
            continue;
        }
        depth += isAny(m_tokens[i].text, {"(", "[", "{"}) ? 1 : isAny(m_tokens[i].text, {")", "]", "}"}) ? -1 : 0;
        if (depth == 0) {
            return i;
        }
    }
    return m_tokens.size() - 1;
}

std::size_t ItemParser::skipTemplate(std::size_t at) const
{
    int depth = 0;
    for (std::size_t i = at; i < m_tokens.size(); ++i) {
        if (m_tokens[i].is("(")) {
            i = closing(i);
        }
        depth += m_tokens[i].is("<") ? 1 : m_tokens[i].is(">") ? -1 : m_tokens[i].is(">>") ? -2 : 0;
        if (depth <= 0) {
            return i + 1;
        }
    }
    return m_tokens.size();
}

std::size_t ItemParser::skipComments(std::size_t at) const
{
    while (at < m_tokens.size() && m_tokens[at].kind == TokenKind::Comment) {
        ++at;
    }
    return at;
}

// Comments directly above belong to what follows; an empty line between them says that they don't.
std::size_t ItemParser::firstAttached(std::size_t at) const
{
    std::size_t first = at;
    while (first > m_at && m_tokens[first - 1].kind == TokenKind::Comment) {
        const std::size_t end = m_tokens[first - 1].end();
        const std::string_view gap = std::string_view(m_text).substr(end, m_tokens[first].begin - end);
        if (std::count(gap.begin(), gap.end(), '\n') > 1) {
            break;
        }
        --first;
    }
    return first;
}

std::size_t ItemParser::withTrailingComment(std::size_t last) const
{
    const bool follows = last + 1 < m_tokens.size() && m_tokens[last + 1].kind == TokenKind::Comment;
    return follows && !m_tokens[last + 1].startsLine ? last + 1 : last;
}

// Q_DECLARE_METATYPE(X) on a line of its own, without a semicolon
bool ItemParser::isLoneMacro(std::size_t begin) const
{
    if (!isLoud(word(begin)) || begin + 1 >= m_tokens.size() || !m_tokens[begin + 1].is("(")) {
        return false;
    }
    const std::size_t next = skipComments(closing(begin + 1) + 1);
    return next >= m_tokens.size() || (m_tokens[next].startsLine && !m_tokens[next].is("{"));
}

std::size_t ItemParser::lineOf(std::size_t at) const
{
    const auto end = m_text.begin() + std::ptrdiff_t(m_tokens[at].begin);
    return std::size_t(std::count(m_text.begin(), end, '\n')) + 1;
}

std::string_view ItemParser::word(std::size_t at) const
{
    return at < m_tokens.size() && m_tokens[at].isWord() ? m_tokens[at].text : std::string_view();
}

void ItemParser::fail(std::size_t at, const std::string &why)
{
    if (m_problem.empty()) {
        m_problem = std::to_string(lineOf(std::min(at, m_tokens.size() - 1))) + ": " + why;
    }
}

} // namespace conventions
