#pragma once
#include <functional>
#include <set>
#include <string>
#include <string_view>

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
    // What a class declares itself: inside it these names mean its members.
    static std::set<std::string> members(const std::string &type);
    static bool isKeyword(std::string_view word);
};

} // namespace conventions
