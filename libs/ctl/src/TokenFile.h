// +--------------------------------------------------------------------------------------------------+
// | File:        TokenFile.h                                                                         |
// | Description: The GitHub token named by --token-file.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <map>
#include <string>
#include <vector>

// The GitHub token named by --token-file. It is read once, before the command starts: standard
// input can't be read twice, and a file that is not there stops the command instead of sending a request without a
// token. A token itself is never an argument, where `ps` and the shell's history would keep it.
class TokenFile
{
public:
    static bool load(const std::vector<std::string>& args, std::string* why);
    static std::string text(const std::string& path); // "" for one that load() was not given

private:
    // The file that the argument at `index` names, if it is that option.
    static bool loadAt(const std::vector<std::string>& args, std::size_t index, std::string* why);
    static std::map<std::string, std::string>& all();
};
