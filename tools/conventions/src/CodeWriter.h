#pragma once
#include "Item.h"

#include <string>
#include <vector>

namespace conventions {

// Writes items down again, with the namespaces and #if lines they need around them.
class CodeWriter {
public:
    void add(const Item &item);
    std::string text();

private:
    void leave(std::size_t conditions, std::size_t namespaces);
    static std::string opening(const std::string &condition);
    static std::vector<std::string> joined(const std::vector<std::string> &namespaces);

    std::string m_text;
    std::vector<std::string> m_namespaces;
    std::vector<std::string> m_conditions;
};

} // namespace conventions
