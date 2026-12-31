// +--------------------------------------------------------------------------------------------------+
// | File:        PathTrust.h                                                                         |
// | Description: Who can change a file or folder, as this system keeps its rights: what TrustedPath  |
// |              promises, with a class for each way.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

#include <filesystem>
#include <string>

namespace updraft::base
{

// Who can change a file or folder, as this system keeps its rights: what TrustedPath promises, with a class for each
// way.
class PathTrust
{
public:
    PathTrust() = default;
    PathTrust(const PathTrust&) = delete;
    PathTrust& operator=(const PathTrust&) = delete;
    virtual ~PathTrust() = default;

    static const PathTrust& here();

    virtual bool isTrusted(const std::string& path, std::string* why) const = 0;
    virtual bool isOwnedByUs(const std::string& path) const = 0;
    virtual bool makePrivateDir(const std::string& dir, int posixMode, std::string* why) const = 0;
    virtual bool restrictToOwner(const std::string& path, std::string* why) const = 0;
    virtual bool shareReadOnly(const std::string& path, std::string* why) const = 0;
    virtual bool isPrivate(const std::string& path) const = 0;
    virtual bool onlyAdministratorsChange(const std::string& path) const = 0;

protected:
    static bool fail(std::string* why, std::string m);
    static bool createDirs(const std::string& dir);
    static std::filesystem::path native(const std::string& utf8);
};

} // namespace updraft::base
