#pragma once
#include "Draft.h"
#include "Project.h"
#include "Settings.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace conventions {

// Gives every type a file of its own, and its methods the source file of the same name.
class Splitter {
public:
    Splitter(const Project &project, const Settings &settings);

    const Drafts &drafts() const { return m_drafts; }
    const std::vector<std::string> &problems() const { return m_problems; }
    static std::size_t endOfPreamble(const std::vector<Item> &items);

private:
    struct Plan {
        const SourceFile *file;
        std::vector<Item> items;
        std::vector<std::set<std::string>> places; // for each item: the files it goes to
        std::map<std::string, std::string> names;  // renamed local types
    };

    void collectNames();
    void splitHeader(const SourceFile &file);
    void splitSource(const SourceFile &file);
    void renameLocals(Plan &plan);
    void reportUnused(const Plan &plan);
    void placeTypes(Plan &plan) const;
    void placeMethods(Plan &plan) const;
    static bool isMacroOver(const Plan &plan, std::size_t at, const std::vector<std::string> &types);
    void placeHelpers(Plan &plan) const;
    void placeHelpers(Plan &plan, const std::vector<std::size_t> &open) const;
    static bool isOpen(const Plan &plan, std::size_t at);
    std::vector<std::size_t> neededBy(const Plan &plan, const Item &helper) const;
    bool canOwn(const Plan &plan, std::size_t at, const Item &type) const;
    static std::string lastNeeded(const Plan &plan, std::size_t at, const std::string &owner);
    static bool isInHeader(const Plan &plan, const std::string &type);
    bool placeNested(Plan &plan) const;
    void spellOut(Plan &plan) const;
    static bool isHidden(const Plan &plan, const Item &name, const Item &user);
    static std::set<std::string> placesOfBody(const Plan &plan, const std::string &function);
    void placeRest(Plan &plan) const;
    void shareHelpers(Plan &plan);
    void shareOnce(Plan &plan);
    void keepAliasInside(Plan &plan, std::size_t at);
    void shareHelper(Plan &plan, std::size_t at);
    void moveBodies(Plan &plan) const;
    std::set<std::string> typesOf(const Item &type) const;
    void emit(const Plan &plan);
    bool uses(const Item &user, const Item &helper) const;
    bool hasMember(const Item &user, const std::string &name) const;
    std::string classOf(const Item &item) const;
    std::string freeName(const SourceFile &file, const Item &type) const;
    bool isSuite(const Plan &plan, const std::string &type) const;
    void fail(const SourceFile &file, const Item &item, const std::string &why);

    const Project &m_project;
    const Settings &m_settings;
    std::set<std::string> m_types;
    std::map<std::string, std::set<std::string>> m_members; // of each type
    std::map<std::string, std::set<std::string>> m_files;     // "folder/name" in lower case -> the files a type of that name is in
    std::map<std::string, std::set<std::string>> m_qualified; // "ns::name" -> the same
    std::set<std::string> m_shared; // classes made for helpers
    Drafts m_drafts;
    std::vector<std::string> m_problems;
};

} // namespace conventions
