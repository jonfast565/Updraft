// +--------------------------------------------------------------------------------------------------+
// | File:        FileUndo.h                                                                          |
// | Description: The built-in kinds; each is a step the forward op can have left half done.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"

#include <filesystem>

namespace updraft::uds
{

namespace fs = std::filesystem;

// The built-in kinds; each is a step the forward op can have left half done.
class FileUndo
{
public:
    static std::string str(const base::Json& a, const char* key) { return a[key].asString(); }

    static int mode(const base::Json& a, int def) { return int(a["mode"].asInt(def)); }

    static bool isRealDir(const std::string& p)
    {
        std::error_code ec;

        return fs::is_directory(fs::symlink_status(base::Fs::path(p), ec));
    }

    static bool exists(const std::string& p) // follows links, as QFileInfo::exists did
    {
        std::error_code ec;

        return fs::exists(fs::status(base::Fs::path(p), ec));
    }

    static std::string removeFile(const base::Json& a);

    static std::string removeDir(const base::Json& a);

    static std::string restoreFile(const base::Json& a);

    static std::string restoreMove(const base::Json& a);

    static std::string chmod(const base::Json& a);

    static std::string restoreSymlink(const base::Json& a);

    static std::string makeDir(const base::Json& a);
};

} // namespace updraft::uds
