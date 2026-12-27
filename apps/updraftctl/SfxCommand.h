// +--------------------------------------------------------------------------------------------------+
// | File:        SfxCommand.h                                                                        |
// | Description: updraftctl sfx FILE.upkg -o INSTALLER: one file, the setup stub with the package    |
// |              (and its signature) appended.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"

#include <optional>
#include <string>
#include <vector>

// updraftctl sfx FILE.upkg -o INSTALLER: one file, the setup stub with the package (and its signature) appended.
class SfxCommand
{
public:
    static int run(const std::vector<std::string>& args);

private:
    static bool exists(const std::string& path);
    static updraft::base::CommandLine options();
    // The exit code when there is nothing more to do: a usage mistake, or --help.
    static std::optional<int> readArguments(const std::vector<std::string>& args, updraft::base::CommandLine* line);
    static int readSignature(const updraft::base::CommandLine& line, std::string* signature);
    static std::string defaultStub();
    static int signInPlace(const std::string& cmd, const std::string& outFile, const std::string& pkgPath);
};
