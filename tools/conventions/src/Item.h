#pragma once
#include "ItemKind.h"

#include <set>
#include <string>
#include <vector>

namespace conventions {

// Something at file level: a type, a function, a constant. Its text has the comments that belong to it.
struct Item {
    ItemKind kind = ItemKind::Loose;
    std::string name;
    std::vector<std::string> also;       // b and c of int a, b, c;
    std::vector<std::string> owner;      // A and B of A::B::name
    std::vector<std::string> namespaces; // from the outside in; "" is one without a name
    std::vector<std::string> conditions; // what the #if lines around it ask for
    std::string text;
    std::string aliases; // what a type gets into its body: short names,
    std::string shared;  // helpers that others call, too,
    std::string helpers; // and its own
    std::set<std::string> words; // every name in its code
    bool isStatic = false;
    bool isTemplate = false;
    bool isObjC = false;
    bool isEnum = false;
    bool isDeclaration = false; // of a function: it has no body here
    std::size_t line = 0;
    std::size_t begin = 0; // where its text is in the file

    bool isLocal() const;
    bool isUsedBy(const Item &other) const;
};

inline bool Item::isLocal() const
{
    for (const std::string &name : namespaces) {
        if (name.empty()) {
            return true;
        }
    }
    return isStatic;
}

inline bool Item::isUsedBy(const Item &other) const
{
    bool used = other.words.count(name) > 0;
    for (const std::string &one : also) {
        used = used || other.words.count(one) > 0;
    }
    return used;
}

} // namespace conventions
