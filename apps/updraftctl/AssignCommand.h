// +--------------------------------------------------------------------------------------------------+
// | File:        AssignCommand.h                                                                     |
// | Description: updraftctl fleet assign|requests: which software of the catalogue is put on which   |
// |              machines, and answers to those who asked for some (Assignments.h of the fleet       |
// |              server, which signs what follows).                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <optional>
#include <string>
#include <vector>

// updraftctl fleet assign|requests: which software of the catalogue is put on which machines, and answers to those who
// asked for some (Assignments.h of the fleet server, which signs what follows).
class AssignCommand
{
public:
    static bool owns(const std::string& verb);
    static int run(const std::vector<std::string>& args); // the verb and its arguments

private:
    using Json = updraft::base::Json;

    static updraft::base::CommandLine options();
    static std::string machines(std::int64_t n);
    static std::string joined(const updraft::base::Json& list);
    static bool number(const std::string& s);
    // The exit code when there is nothing more to do: a mistake, or --help.
    static std::optional<int> readArguments(const std::vector<std::string>& args, updraft::base::CommandLine* line);

    explicit AssignCommand(const updraft::base::CommandLine& p)
        : m_p(p),
          m_args(p.positional().begin() + 1, p.positional().end())
    {}

    int runRequests() const;
    int runAssign() const;
    int list() const;
    int show(const std::string& id) const;
    int add(const std::vector<std::string>& packages) const;
    int confirm(const std::string& id) const;
    int retry(const std::string& id) const;
    int end(const std::string& id) const;
    int requests() const;
    int answer(const std::string& id, bool approve) const;

    Json target() const;                            // null: no machines were named
    bool agreed(const std::string& question) const; // --yes, or typed
    std::optional<Json> call(const std::string& method, const std::string& path, const Json& body,
                             std::string* why) const;
    static std::string who(const Json& target);
    static std::string what(const Json& assignment);
    static int bad(const std::string& why); // a usage mistake
    static int fail(const std::string& why);

    const updraft::base::CommandLine& m_p;
    std::vector<std::string> m_args;
};
