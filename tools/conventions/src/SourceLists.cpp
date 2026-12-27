#include "SourceLists.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <regex>

namespace conventions {

SourceLists::SourceLists(const std::filesystem::path &root, const Drafts &drafts) : m_root(root)
{
    for (const auto &[path, draft] : drafts) {
        m_files.insert(path);
        const bool isSource = !path.ends_with(".h");
        const bool hasMoc = std::any_of(draft.items.begin(), draft.items.end(), [](const Item &item) {
            return item.words.count("Q_OBJECT") || item.words.count("Q_GADGET") || item.words.count("QML_ELEMENT");
        });
        for (const std::string &origin : draft.origins) {
            // A header made from a source file is found by itself, unless Qt has to read it.
            if (isSource || origin.ends_with(".h") || hasMoc) {
                m_pieces[origin].push_back(path);
            }
        }
    }
}

void SourceLists::rewrite() const
{
    std::vector<std::filesystem::path> lists;
    for (const char *folder : {"libs", "apps", "tests", "cmake"}) {
        for (const auto &entry : std::filesystem::recursive_directory_iterator(m_root / folder)) {
            const std::string name = entry.path().filename().string();
            if (name == "CMakeLists.txt" || name.ends_with(".cmake")) {
                lists.push_back(entry.path());
            }
        }
    }
    for (const std::filesystem::path &list : lists) {
        std::ifstream in(list, std::ios::binary);
        const std::string before(std::istreambuf_iterator<char>(in), {});
        const std::string folder = std::filesystem::relative(list.parent_path(), m_root).generic_string();
        const std::string after = rewritten(folder, before);
        if (after != before) {
            std::ofstream(list, std::ios::binary) << after;
        }
    }
}

std::string SourceLists::rewritten(const std::string &folder, const std::string &text) const
{
    return withStems(withFiles(folder, text));
}

std::string SourceLists::withFiles(const std::string &folder, const std::string &text) const
{
    static const std::regex name(R"((["]?)([\w./${}-]+\.(?:cpp|mm|h))(["]?))");
    std::string out;
    std::size_t done = 0;
    for (std::sregex_iterator it(text.begin(), text.end(), name), end; it != end; ++it) {
        const std::string written = (*it)[2];
        std::string path = written;
        std::string base = folder + "/";
        for (const char *root : {"${UPDRAFT_ROOT}/", "${PROJECT_SOURCE_DIR}/", "${CMAKE_SOURCE_DIR}/"}) {
            if (path.starts_with(root)) {
                path = path.substr(std::string(root).size());
                base.clear();
            }
        }
        if (path.starts_with("${CMAKE_CURRENT_SOURCE_DIR}/")) {
            path = path.substr(28);
        }
        path = std::filesystem::path(base + path).lexically_normal().generic_string();
        if (written.starts_with("${") && !m_pieces.count(path)) {
            path = onlyOneNamed(written.substr(written.rfind('/') + 1));
        }
        const std::vector<std::string> pieces = piecesOf(path);
        const std::size_t at = std::size_t(it->position());
        const std::size_t comment = text.rfind('#', at);
        const bool noted = comment != std::string::npos && text.find('\n', comment) > at;
        if (noted || pieces.empty() || (pieces.size() == 1 && pieces[0] == path)) {
            continue;
        }
        const std::string prefix = written.substr(0, written.rfind('/') + 1);
        out += text.substr(done, at - done);
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            out += (i > 0 ? " " : "") + (*it)[1].str() + prefix + pieces[i].substr(pieces[i].rfind('/') + 1) + (*it)[3].str();
        }
        done = at + std::size_t(it->length());
    }
    return out + text.substr(done);
}

// foreach(_f IN ITEMS Url Text) ... "${UPDRAFT_ROOT}/libs/base/src/${_f}.cpp"
std::string SourceLists::withStems(const std::string &text) const
{
    static const std::regex loop(R"re((foreach\((\w+) IN ITEMS)([^)]*)(\)\s*\n[^\n]*"\$\{UPDRAFT_ROOT\}/([\w/]+/)\$\{\2\}\.cpp"))re");
    std::string out;
    std::size_t done = 0;
    for (std::sregex_iterator it(text.begin(), text.end(), loop), end; it != end; ++it) {
        out += text.substr(done, std::size_t(it->position()) - done) + (*it)[1].str();
        const std::string folder = (*it)[5];
        std::set<std::string> seen;
        const std::string stems = (*it)[3];
        static const std::regex word(R"([\w/]+)");
        for (std::sregex_iterator stem(stems.begin(), stems.end(), word), last; stem != last; ++stem) {
            const std::string path = folder + stem->str() + ".cpp";
            std::vector<std::string> pieces = piecesOf(path);
            if (pieces.empty() && m_files.count(path)) {
                pieces = {path};
            }
            for (const std::string &piece : pieces) {
                const std::string now = piece.substr(folder.size(), piece.size() - folder.size() - 4);
                if (piece.ends_with(".cpp") && seen.insert(now).second) {
                    out += " " + now;
                }
            }
        }
        out += (*it)[4].str();
        done = std::size_t(it->position() + it->length());
    }
    return out + text.substr(done);
}

// For a folder in a variable: the file of that name, when there is only one.
std::string SourceLists::onlyOneNamed(const std::string &name) const
{
    std::string only;
    for (const auto &[path, pieces] : m_pieces) {
        if (path.ends_with("/" + name)) {
            if (!only.empty()) {
                return {};
            }
            only = path;
        }
    }
    return only;
}

std::vector<std::string> SourceLists::piecesOf(const std::string &path) const
{
    const auto found = m_pieces.find(path);
    return found == m_pieces.end() ? std::vector<std::string>() : found->second;
}

} // namespace conventions
