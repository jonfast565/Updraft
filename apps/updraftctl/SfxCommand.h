// +--------------------------------------------------------------------------------------------------+
// | File:        SfxCommand.h                                                                        |
// | Description: updraftctl sfx FILE.upkg -o INSTALLER: one file, the setup stub with the package    |
// |              (and its signature) appended.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

// updraftctl sfx FILE.upkg -o INSTALLER: one file, the setup stub with the package (and its signature) appended.
class SfxCommand
{
public:
    static int run(const std::vector<std::string>& args);

private:
    static bool exists(const std::string& path);
    static std::string defaultStub();
    static int signInPlace(const std::string& cmd, const std::string& outFile, const std::string& pkgPath);
};
