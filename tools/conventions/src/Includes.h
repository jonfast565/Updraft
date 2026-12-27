#pragma once
#include "Project.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace conventions {

// Who includes whom, as the files are written.
class Includes {
public:
    struct Line {
        std::string name;    // as written: <vector> or "updraft/base/Url.h"
        std::string path;    // the file of the project, or ""
        std::vector<std::string> conditions;
        std::size_t begin = 0;
        std::string text;
    };

    explicit Includes(const Project &project);

    const std::vector<Line> &of(const std::string &path) const;
    const std::set<std::string> &reached(const std::string &path) const; // files, and <headers>

private:
    std::string resolve(const SourceFile &from, const std::string &name) const;

    std::map<std::string, std::vector<std::string>> m_byName;
    std::map<std::string, std::vector<Line>> m_lines;
    mutable std::map<std::string, std::set<std::string>> m_reached;
};

} // namespace conventions
