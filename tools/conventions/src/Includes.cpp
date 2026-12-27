#include "Includes.h"

#include <algorithm>
#include <filesystem>

namespace conventions {

Includes::Includes(const Project &project)
{
    for (const SourceFile &file : project.files()) {
        m_byName[std::filesystem::path(file.path()).filename().string()].push_back(file.path());
    }
    for (const SourceFile &file : project.files()) {
        std::vector<Line> &lines = m_lines[file.path()];
        for (const Item &item : file.items()) {
            if (item.kind != ItemKind::Directive || (item.name != "include" && item.name != "import")) {
                continue;
            }
            const std::size_t open = item.text.find_first_of("<\"", item.text.rfind("#i"));
            const std::size_t close = item.text.find_first_of(">\"", open + 1);
            if (open == std::string::npos || close == std::string::npos) {
                continue;
            }
            Line line;
            line.name = item.text.substr(open, close + 1 - open);
            line.conditions = item.conditions;
            line.begin = item.begin + item.text.rfind("#i");
            line.text = item.text;
            if (line.name[0] == '"') {
                line.path = resolve(file, line.name.substr(1, line.name.size() - 2));
            }
            lines.push_back(line);
        }
    }
}

const std::vector<Includes::Line> &Includes::of(const std::string &path) const
{
    static const std::vector<Line> none;
    const auto found = m_lines.find(path);
    return found == m_lines.end() ? none : found->second;
}

const std::set<std::string> &Includes::reached(const std::string &path) const
{
    const auto known = m_reached.find(path);
    if (known != m_reached.end()) {
        return known->second;
    }
    std::set<std::string> all;
    std::vector<std::string> open = {path};
    while (!open.empty()) {
        const std::string next = open.back();
        open.pop_back();
        for (const Line &line : of(next)) {
            const std::string &target = line.path.empty() ? line.name : line.path;
            if (all.insert(target).second && !line.path.empty()) {
                open.push_back(line.path);
            }
        }
    }
    return m_reached[path] = std::move(all);
}

std::string Includes::resolve(const SourceFile &from, const std::string &name) const
{
    const std::string here = (std::filesystem::path(from.folder()) / name).lexically_normal().generic_string();
    const auto found = m_byName.find(std::filesystem::path(name).filename().string());
    if (found == m_byName.end()) {
        return {};
    }
    const std::vector<std::string> &paths = found->second;
    if (std::find(paths.begin(), paths.end(), here) != paths.end()) {
        return here;
    }
    std::string best;
    std::size_t bestShared = 0;
    for (const std::string &path : paths) {
        if (!path.ends_with("/" + name)) {
            continue;
        }
        const auto end = std::mismatch(path.begin(), path.end(), from.path().begin(), from.path().end()).first;
        std::size_t shared = 1 + std::size_t(end - path.begin());
        shared += path.find("/support/") != std::string::npos ? 1 : 0;
        const bool isNearer = shared == bestShared && path.size() < best.size(); // tests/support before tests/gui/support
        if (shared > bestShared || isNearer) {
            best = path;
            bestShared = shared;
        }
    }
    return best;
}

} // namespace conventions
