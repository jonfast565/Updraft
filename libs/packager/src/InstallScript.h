// +--------------------------------------------------------------------------------------------------+
// | File:        InstallScript.h                                                                     |
// | Description: Writes the install script of a package made by the packager.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The install script of a package made here.

#include "updraft/packager/Finding.h"
#include "updraft/packager/Recipe.h"

#include <string>

namespace updraft::packager
{

class InstallScript
{
public:
    // `file` is what the one file of the package is called in it; "" when it holds a folder.
    static std::string text(const Finding& found, const Recipe& recipe, const std::string& file);

private:
    static std::string quoted(const std::string& text); // as the script language wants a text without variables
    static std::string command(const std::string& os, const std::string& file,
                               const std::vector<std::string>& arguments, bool ownInterpreter);
    static std::string offer(const Recipe& recipe, const std::string& where, const std::string& file);
    static std::string started(const Finding& found, const Recipe& recipe);
};

} // namespace updraft::packager
