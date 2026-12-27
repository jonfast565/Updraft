#include "Project.h"

#include <fstream>
#include <iterator>

namespace conventions {

Project::Texts Project::load(const std::filesystem::path &root)
{
    Texts texts;
    for (const char *folder : {"libs", "apps", "tests"}) {
        for (const auto &entry : std::filesystem::recursive_directory_iterator(root / folder)) {
            const std::string path = std::filesystem::relative(entry.path(), root).generic_string();
            if (entry.is_regular_file() && isOurs(path)) {
                std::ifstream in(entry.path(), std::ios::binary);
                texts[path] = std::string(std::istreambuf_iterator<char>(in), {});
            }
        }
    }
    return texts;
}

void Project::save(const std::filesystem::path &root, const Texts &before, const Texts &after)
{
    for (const auto &[path, text] : before) {
        if (!after.count(path)) {
            std::filesystem::remove(root / path);
        }
    }
    for (const auto &[path, text] : after) {
        const auto old = before.find(path);
        if (old == before.end() || old->second != text) {
            std::filesystem::create_directories((root / path).parent_path());
            std::ofstream(root / path, std::ios::binary) << text;
        }
    }
}

Project::Project(const Texts &texts)
{
    for (const auto &[path, text] : texts) {
        m_byPath[path] = m_files.size();
        m_files.emplace_back(path, text);
    }
}

const SourceFile *Project::find(const std::string &path) const
{
    const auto found = m_byPath.find(path);
    return found == m_byPath.end() ? nullptr : &m_files[found->second];
}

bool Project::isOurs(const std::string &path)
{
    for (const char *other : {"libs/legacy/cross/zlib/", "libs/legacy/cross/m68k/", "tests/parity/uds/reference/"}) {
        if (path.starts_with(other)) {
            return false;
        }
    }
    return path.ends_with(".h") || path.ends_with(".cpp") || path.ends_with(".mm");
}

} // namespace conventions
