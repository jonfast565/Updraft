#include "Survey.h"

#include <iostream>
#include <map>
#include <set>

namespace conventions {

namespace {

// Which classes of a source file need a helper, by themselves or through another helper.
std::set<std::string> usersOf(const SourceFile &file, const std::string &helper, std::set<std::string> &seen)
{
    std::set<std::string> users;
    if (!seen.insert(helper).second) {
        return users;
    }
    for (const Item &item : file.items()) {
        if (!item.words.count(helper) || (item.name == helper && item.owner.empty())) {
            continue;
        }
        if (item.kind == ItemKind::TestCase) {
            users.insert("(tests)");
        } else if (!item.owner.empty()) {
            users.insert(item.owner.front());
        } else if (item.kind == ItemKind::Type || item.name == "main") {
            users.insert(item.name);
        } else {
            users.merge(usersOf(file, item.name, seen));
        }
    }
    return users;
}

} // namespace

void Survey::print(const Project &project)
{
    std::map<std::string, int> counts;
    std::map<std::string, std::vector<std::string>> places;
    std::vector<std::string> shared;
    for (const SourceFile &file : project.files()) {
        const std::string area = file.path().substr(0, file.path().find('/'));
        ++counts[area + " files"];
        if (!file.problem().empty()) {
            std::cout << "PROBLEM " << file.path() << ":" << file.problem() << "\n";
        }
        for (const Item &item : file.items()) {
            if (item.kind == ItemKind::Type && item.owner.empty()) {
                places[file.folder() + "/" + item.name].push_back(file.path() + (item.isLocal() ? " (local)" : ""));
                ++counts[area + (item.isLocal() ? " types, local" : " types")];
            }
            const bool helper = item.owner.empty() && !item.isTemplate && item.name != "main" &&
                                !item.name.starts_with("operator") &&
                                (item.kind == ItemKind::Function || (item.kind == ItemKind::Loose && item.isLocal()));
            if (!helper) {
                continue;
            }
            const std::string kind = item.kind == ItemKind::Function ? " functions" : " constants";
            std::set<std::string> seen;
            const auto users = usersOf(file, item.name, seen);
            const std::string how = !item.isLocal() ? ", not local" : users.empty() ? ", no user" : users.size() == 1 ? (users.count("(tests)") ? ", tests only" : ", one class") : ", shared";
            ++counts[area + kind + how];
            if (how == ", not local") {
                std::cout << "OPEN " << file.path() << ":" << item.line << " " << item.name << "\n";
            }
            if (how == ", shared") {
                std::string line = file.path() + ":" + std::to_string(item.line) + " " + item.name + kind + " <-";
                for (const auto &user : users) {
                    line += " " + user;
                }
                shared.push_back(line);
            }
        }
    }
    for (const auto &[what, count] : counts) {
        std::cout << count << "\t" << what << "\n";
    }
    for (const auto &[place, files] : places) {
        if (files.size() > 1) {
            std::cout << "SAME " << place << " <-";
            for (const auto &file : files) {
                std::cout << " " << file;
            }
            std::cout << "\n";
        }
    }
    for (const auto &line : shared) {
        std::cout << "SHARED " << line << "\n";
    }
}

} // namespace conventions
