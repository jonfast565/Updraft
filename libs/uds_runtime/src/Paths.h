// +--------------------------------------------------------------------------------------------------+
// | File:        Paths.h                                                                             |
// | Description: The path checks and filesystem steps of the file ops, spelled as QFileInfo, QFile   |
// |              and QDir behaved.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpEnv.h"

#include <cmath>
#include <filesystem>

namespace updraft::uds
{

namespace fs = std::filesystem;

// The path checks and filesystem steps of the file ops, spelled as QFileInfo, QFile and QDir behaved.
class Paths
{
public:
    static std::int64_t sizeOf(const std::string& p) // of what a link points to; 0 when missing
    {
        std::error_code ec;
        const auto result = fs::file_size(base::Fs::path(p), ec);

        return ec ? 0 : std::int64_t(result);
    }

    static std::string absoluteFolder(const std::string& p) { return Files::folderOf(base::Fs::absolutePath(p)); }

    static bool isEmptyDir(const std::string& dir) // an unreadable folder lists nothing
    {
        std::error_code ec;
        fs::directory_iterator it(base::Fs::path(dir), ec);

        return ec || it == fs::directory_iterator();
    }

    static bool isDangerousRoot(const OpEnv& env, const std::string& p);

    static bool insideInstDir(const OpEnv& env, const std::string& p)
    {
        const std::string inst = base::Fs::cleanPath(env.var("INSTDIR"));

        return !inst.empty() && (p == inst || p.starts_with(inst + '/'));
    }

    static bool safeRelative(const std::string& rel);

    // QJsonValue::toInt(def): a whole number in int range, else def.
    static int jsonInt(const base::Json& v, int def);

    static bool utf16Less(const std::string& a, const std::string& b)
    {
        return base::Text::toUtf16(a) < base::Text::toUtf16(b);
    }
};

} // namespace updraft::uds
