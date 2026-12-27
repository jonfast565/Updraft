#pragma once
#include "Project.h"

#include <filesystem>
#include <string>

namespace conventions {

// Lays code out as .clang-format says, braces included. Throws when anything but braces and white space would change.
class Formatter {
public:
    explicit Formatter(const std::filesystem::path &style);

    Project::Texts format(const Project::Texts &texts) const;
    std::string format(const std::string &path, const std::string &text) const;

private:
    static void compare(const std::string &path, const std::string &before, const std::string &after);

    std::string m_style;
};

} // namespace conventions
