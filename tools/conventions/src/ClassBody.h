#pragma once
#include <string>

namespace conventions {

// The text of a class, to put members into.
class ClassBody {
public:
    explicit ClassBody(std::string text);

    // With members at the start: names for itself, what others call, and its own helpers.
    std::string with(const std::string &aliases, const std::string &shared, const std::string &helpers) const;
    // With private members at the end.
    std::string withPrivate(const std::string &code) const;
    bool isStruct() const { return m_isStruct; }

private:
    std::string m_text;
    std::string m_lastAccess;
    std::size_t m_open = 0;
    std::size_t m_close = 0;
    bool m_isStruct = false;
};

} // namespace conventions
