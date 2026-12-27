#pragma once
#include "Item.h"

#include <string>
#include <vector>

namespace conventions {

// One file of the project and what is in it.
class SourceFile {
public:
    SourceFile(std::string path, std::string text);

    const std::string &path() const { return m_path; }
    const std::string &text() const { return m_text; }
    const std::vector<Item> &items() const { return m_items; }
    const std::string &problem() const { return m_problem; }
    std::string stem() const;
    std::string folder() const;
    bool isHeader() const { return m_path.ends_with(".h"); }

private:
    std::string m_path;
    std::string m_text;
    std::vector<Item> m_items;
    std::string m_problem;
};

} // namespace conventions
