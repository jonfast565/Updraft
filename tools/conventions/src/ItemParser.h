#pragma once
#include "Item.h"
#include "Token.h"

#include <string>
#include <vector>

namespace conventions {

// Reads the items of a file. problem() names the first place it could not make sense of; then nothing of the file may be moved.
class ItemParser {
public:
    explicit ItemParser(const std::string &text);

    std::vector<Item> read();
    const std::string &problem() const { return m_problem; }

private:
    void readScope(bool nested);
    void readDirective();
    void readNamespace(std::size_t first);
    void readItem(std::size_t first);
    void readObjC(std::size_t first);
    void classify(Item &item, std::size_t begin, std::size_t end) const;
    void nameFunction(Item &item, std::size_t begin, std::size_t paren) const;
    static bool isValueName(const std::string &name);
    void nameOthers(Item &item, std::size_t begin, std::size_t end) const;
    bool isType(Item &item, std::size_t begin, std::size_t end) const;
    void add(Item item, std::size_t first, std::size_t last);
    void collectWords(Item &item, std::size_t begin, std::size_t end) const;
    void fail(std::size_t at, const std::string &why);

    std::size_t endOfItem(std::size_t begin) const;
    std::size_t closing(std::size_t open) const;
    std::size_t skipTemplate(std::size_t at) const;
    std::size_t skipComments(std::size_t at) const;
    std::size_t firstAttached(std::size_t at) const;
    std::size_t withTrailingComment(std::size_t last) const;
    bool isLoneMacro(std::size_t begin) const;
    std::size_t lineOf(std::size_t at) const;
    std::string_view word(std::size_t at) const;

    const std::string &m_text;
    std::vector<Token> m_tokens;
    std::vector<Item> m_items;
    std::vector<std::string> m_namespaces;
    std::vector<std::string> m_conditions;
    std::vector<std::string> m_passed; // for each #if: the conditions of its earlier branches, negated
    std::string m_problem;
    std::size_t m_at = 0;
};

} // namespace conventions
