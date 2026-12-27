#pragma once
#include "SourceFile.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace conventions {

// All C++ code of the repository that is ours.
class Project {
public:
    using Texts = std::map<std::string, std::string>;

    static Texts load(const std::filesystem::path &root);
    static void save(const std::filesystem::path &root, const Texts &before, const Texts &after);
    explicit Project(const Texts &texts);

    const std::vector<SourceFile> &files() const { return m_files; }
    const SourceFile *find(const std::string &path) const;

private:
    static bool isOurs(const std::string &path);

    std::vector<SourceFile> m_files;
    std::map<std::string, std::size_t> m_byPath;
};

} // namespace conventions
