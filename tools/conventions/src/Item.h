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
    std::vector<std::string> owner;      // A and B of A::B::name
    std::vector<std::string> namespaces; // from the outside in; "" is one without a name
    std::vector<std::string> conditions; // what the #if lines around it ask for
    std::string text;
    std::set<std::string> words; // every name in its code
    bool isStatic = false;
    bool isTemplate = false;
    bool isObjC = false;
    bool isDeclaration = false; // of a function: it has no body here
    std::size_t line = 0;
    std::size_t begin = 0; // where its text is in the file

    bool isLocal() const;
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

} // namespace conventions
