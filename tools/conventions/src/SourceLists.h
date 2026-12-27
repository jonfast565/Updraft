#pragma once
#include "Draft.h"

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace conventions {

// Names the new files wherever a CMake file names those they came from.
class SourceLists {
public:
    SourceLists(const std::filesystem::path &root, const Drafts &drafts);

    void rewrite() const;

private:
    std::string rewritten(const std::string &folder, const std::string &text) const;
    std::string withFiles(const std::string &folder, const std::string &text) const;
    std::string withStems(const std::string &text) const;
    std::string onlyOneNamed(const std::string &name) const;
    std::vector<std::string> piecesOf(const std::string &path) const;

    std::filesystem::path m_root;
    std::map<std::string, std::vector<std::string>> m_pieces; // old file -> the files its code is in now, that a list has to name
    std::set<std::string> m_files;
};

} // namespace conventions
