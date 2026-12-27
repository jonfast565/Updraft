#pragma once
#include <string>
#include <vector>

// updraftctl sfx FILE.upkg -o INSTALLER: one file, the setup stub with the package (and its signature) appended.
class SfxCommand
{
public:
    static int run(const std::vector<std::string>& args);
};
