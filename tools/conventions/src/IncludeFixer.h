#pragma once
#include "Draft.h"
#include "Includes.h"
#include "Project.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace conventions {

// Gives every file the includes it needs after code has moved, and writes the files.
class IncludeFixer {
public:
    IncludeFixer(const Project &before, const Drafts &drafts);

    Project::Texts texts() const;
    const std::vector<std::string> &problems() const { return m_problems; }

private:
    struct Home {
        std::string from; // the file it was in
        std::string to;
        std::size_t order = 0;
        std::vector<std::string> namespaces;
        bool isType = false;
        bool isShort = false; // only a "using" for a name from elsewhere
    };
    struct Wanted {
        std::string name; // as it is written
        std::string path; // the file of the project, or ""
        std::vector<std::string> conditions;
        bool operator==(const Wanted &) const = default;
    };
    struct File {
        const Draft *draft = nullptr;
        std::set<std::string> words;
        std::set<std::string> always; // the words outside of any #if
        std::set<std::string> standard;
        std::set<std::string> spaces; // all the namespaces it is in or names
        std::vector<Wanted> wanted;
        std::vector<Item> forwards;
        std::map<std::string, std::size_t> order; // by origin
        bool hasPlatformCode = false;
        bool hasLiterals = false;
        bool callsSystem = false;
    };

    void readDrafts();
    void readHomes();
    void readSpaces();
    bool isUnknown(const std::string &path, const Item &item) const;
    void startWith(const std::string &path, File &file);
    void keepSystem(const std::string &path, File &file, const std::string &origin);
    void keepProject(const std::string &path, File &file, const std::string &origin);
    void addSiblings(const std::string &path, File &file);
    bool addMissing(const std::string &path, File &file);
    void addForwards(const std::string &path, File &file);
    void want(File &file, const Wanted &wanted);
    void checkCycles();

    static std::string spaceOf(const Item &item);
    bool isIdle(const Item &item, const File &file) const;
    bool names(const File &file, const std::string &piece) const;
    bool fits(const File &file, const Home &home) const;
    bool usesHeader(const File &file, const std::string &header) const;
    bool isNamed(const std::string &origin, const std::string &header) const;
    bool lacksQt(const File &file, const std::string &origin) const;
    bool isBefore(const File &file, const Home &home) const;
    std::set<std::string> reachedBefore(const File &file) const;
    std::set<std::string> reachedNow(const std::string &path) const;
    static std::string nameFor(const std::string &from, const std::string &path);
    static bool isDroppable(const std::string &header);
    std::string rebuilt(const std::string &path, const File &file) const;
    std::string edited(const std::string &path, const File &file) const;
    static void write(std::string &out, const std::vector<Wanted> &wanted);

    const Project &m_before;
    const Drafts &m_drafts;
    Includes m_includes;
    std::map<std::string, File> m_files;
    std::map<std::string, std::set<std::string>> m_opened;       // the namespaces a header opens for who includes it
    std::map<std::string, std::vector<Item>> m_opens;            // a namespace -> the "using namespace" lines in it
    std::map<std::string, std::set<std::string>> m_spaces;       // the namespaces a file has: "updraft::agent"
    std::set<std::string> m_qt;                                  // the headers of Qt that the project uses
    std::map<std::string, std::vector<Home>> m_homes;            // by name
    std::map<std::string, std::set<std::string>> m_names;        // what a header has, by its new path
    std::map<std::string, std::vector<std::string>> m_pieces;    // what a header became
    std::map<std::string, std::vector<std::string>> m_parts;     // what any file became
    std::vector<std::string> m_problems;
};

} // namespace conventions
