#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

// updraftctl fleet category|smart-group: what the machines are sorted by on the fleet server (fleet::MachineCategories, fleet::SmartGroups).
class SortingCommand
{
public:
    static bool owns(const std::string& verb);
    static int run(const std::vector<std::string>& args); // the verb and its arguments

private:
    using Json = updraft::base::Json;

    explicit SortingCommand(const updraft::base::CommandLine& p)
        : m_p(p),
          m_args(p.positional().begin() + 1, p.positional().end())
    {}

    int category() const;
    int showCategories() const;
    int saveCategory(const std::string& id, const std::string& value) const; // value "": the category itself
    int removeCategory(const std::string& id, const std::string& value) const;
    int setValue(const std::string& id, const std::string& value) const; // value "": not set
    int smartGroup() const;
    int showGroups() const;
    int saveGroup(const std::string& id) const;
    int removeGroup(const std::string& id) const;

    // Reads the list called `name` at `path`, lets `edit` change it ("" or why not) and puts it back, if nobody else did meanwhile.
    int edit(const std::string& path, const char* name, const std::function<std::string(Json* list)>& edit) const;
    std::optional<Json> call(const std::string& method, const std::string& path, const Json& body,
                             std::string* why) const;
    static int bad(const std::string& why); // a usage mistake
    static int fail(const std::string& why);

    const updraft::base::CommandLine& m_p;
    std::vector<std::string> m_args;
};
