#pragma once
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace conventions {

// Names in code, and changing them.
class Words {
public:
    // Names that something at file level could be meant by: not what follows . -> or a type's ::
    static std::set<std::string> used(const std::string &code);
    // vector for std::vector
    static std::set<std::string> standard(const std::string &code);
    // `change` gets a name and what follows it, and answers with what replaces it, or with the name itself.
    using Change = std::function<std::string(std::string_view word, std::string_view next)>;
    static std::string replaced(const std::string &code, const Change &change);
    // Not where a parameter or a variable of that name is meant. In a type that is asked for each member.
    static std::string replacedUnlessLocal(const std::string &code, bool isType, const Change &change);
    static bool isLocal(const std::string &code, const std::string &name);
    // updraft::desk::fill for a `fill` in these namespaces, and changing that to Owner::fill
    static bool isQualified(const std::string &code, const std::vector<std::string> &spaces, const std::string &name);
    static std::string requalified(const std::string &code, const std::vector<std::string> &spaces,
                                   const std::string &name, const std::string &owner);
    static bool isBefore(const std::string &code, const std::string &name, const std::string &type);
    // What a class declares itself: inside it these names mean its members.
    static std::set<std::string> members(const std::string &type);
    static bool hasLiterals(const std::string &code); // 5s, "text"sv
    static bool callsSystem(const std::string &code); // ::bind(...), AF_INET
    static bool isKeyword(std::string_view word);
};

} // namespace conventions
