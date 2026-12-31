// +--------------------------------------------------------------------------------------------------+
// | File:        InstallerCommand.h                                                                  |
// | Description: The updraftctl command that makes an installer of the system's own kind from a file |
// |              or a folder, without an Updraft package in between and for computers without        |
// |              Updraft.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/packager/Finding.h"
#include "updraft/packager/Recipe.h"

#include <string>
#include <vector>

// The updraftctl command that makes an installer of the system's own kind from a file or a folder, without an Updraft
// package in between and for computers without Updraft.
class InstallerCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "installer"

private:
    static updraft::base::CommandLine options();
    static int usage(const std::string& why);
    static std::string kindOf(const updraft::base::CommandLine& line); // "deb"; "" when it is none of these
    // The system the format is for and how it is made: for the one that was named, or for the likeliest that takes it.
    static bool choose(const updraft::packager::Finding& found, const std::string& kind, const std::string& system,
                       updraft::packager::Recipe* recipe);
    static updraft::packager::Recipe recipeOf(const updraft::packager::Finding& found,
                                              const updraft::base::CommandLine& line);
    static std::string optionOf(updraft::packager::Recipe::Field field); // what sets it: "--name"
    static int make(const updraft::packager::Finding& found, const updraft::packager::Recipe& recipe,
                    const std::string& output);
};
