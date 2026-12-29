// +--------------------------------------------------------------------------------------------------+
// | File:        InstallerCommand.h                                                                  |
// | Description: The updraftctl command that makes an installer of the system's own kind from a file |
// |              or a folder, without an Updraft package in between and for computers without        |
// |              Updraft.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/packager/Finding.h"
#include "updraft/packager/Recipe.h"

#include <optional>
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
    static std::optional<updraft::packager::Recipe::Way> wayOf(const updraft::base::CommandLine& line);
    // The system the format is for: the one that was named, or the likeliest that takes it. "" when none does.
    static std::string systemFor(const updraft::packager::Finding& found, updraft::packager::Recipe::Way way,
                                 const std::string& named);
    static updraft::packager::Recipe recipeOf(const updraft::packager::Finding& found,
                                              const updraft::base::CommandLine& line,
                                              updraft::packager::Recipe::Way way);
    static std::string optionOf(updraft::packager::Recipe::Field field); // what sets it: "--name"
    static int make(const updraft::packager::Finding& found, const updraft::packager::Recipe& recipe,
                    const std::string& output);
};
