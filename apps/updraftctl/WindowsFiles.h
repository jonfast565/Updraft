// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsFiles.h                                                                      |
// | Description: updraftctl fleet netboot windows-files SOURCE --dir DIR [--name PREFIX]: WinPE's    |
// |              three files (the BCD, boot.sdi, boot.wim) copied out of a Windows install ISO,      |
// |              named for the downloads folder, with the profile lines that pin them.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

// updraftctl fleet netboot windows-files SOURCE --dir DIR [--name PREFIX]: WinPE's three files (the BCD, boot.sdi,
// boot.wim) copied out of a Windows install ISO, named for the downloads folder, with the profile lines that pin them.
// SOURCE is the ISO's files (a mounted ISO or a copy of it); on macOS it may be the ISO itself, attached read-only.
class WindowsFiles
{
public:
    static int run(const std::vector<std::string>& args);

private:
    struct Part
    {
        const char* inIso;
        const char* suffix;
        const char* key;
    };

    static int fail(const std::string& msg);

    static const Part kParts[3];
    static int copy(const std::string& root, const std::string& dir, const std::string& prefix);
    static std::string attach(const std::string& iso, const std::string& mountPoint, std::string* why);
    static void detach(const std::string& mountPoint);
};
