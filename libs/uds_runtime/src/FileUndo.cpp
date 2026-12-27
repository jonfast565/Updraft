#include "FileUndo.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/uds/Files.h"

#include <filesystem>

namespace updraft::uds
{

namespace fs = std::filesystem;

std::string FileUndo::removeFile(const base::Json& a)
{
    const std::string p = str(a, "path");
    if (Files::existsAny(p) && !Files::removeFileOrLink(p) && !isRealDir(p))
    {
        return "cannot remove " + p;
    }

    return {};
}

std::string FileUndo::removeDir(const base::Json& a)
{
    const std::string p = str(a, "path");
    std::error_code ec;
    if (isRealDir(p) && fs::is_empty(base::Fs::path(p), ec))
    {
        Files::removeEmptyDir(p); // non-empty: leave user data
    }

    return {};
}

std::string FileUndo::restoreFile(const base::Json& a)
{
    const std::string p = str(a, "path");
    const std::string b = str(a, "backup");

    // Backups are written before their journal row and deleted only after a fully successful rollback, so a
    // missing backup for an entry that is not yet "undone" means the original content is lost.
    if (!exists(b))
    {
        return "backup " + b + " is missing; the original content of " + p + " cannot be restored";
    }

    std::string err;
    if (!Files::copyFile(b, p, &err))
    {
        return err;
    }

    if (const int m = mode(a, -1); m >= 0)
    {
        Files::setMode(p, m);
    }

    return {};
}

std::string FileUndo::restoreMove(const base::Json& a)
{
    const std::string from = str(a, "from");
    const std::string to = str(a, "to");
    std::string err;

    // nothing to move back: fine if the destination is intact (never ran / already undone); both gone: data lost
    if (!Files::existsAny(from))
    {
        return Files::existsAny(to) ? std::string()
                                    : "neither " + from + " nor " + to + " exists; the data cannot be restored";
    }

    if (Files::existsAny(to) && !Files::removeTree(to, &err))
    {
        return err;
    }

    return Files::moveTree(from, to, &err) ? std::string() : err;
}

std::string FileUndo::chmod(const base::Json& a)
{
    const std::string p = str(a, "path");
    if (exists(p) && !Files::setMode(p, mode(a, 0)))
    {
        return "cannot restore permissions of " + p;
    }

    return {};
}

std::string FileUndo::restoreSymlink(const base::Json& a)
{
    const std::string p = str(a, "path");
    std::string err;

    if (Files::existsAny(p))
    {
        return {};
    }

    if (!Files::ensureParent(p, &err))
    {
        return err;
    }

    return Files::makeSymlink(str(a, "target"), p, &err) ? std::string() : err;
}

std::string FileUndo::makeDir(const base::Json& a)
{
    const std::string p = str(a, "path");

    if (!exists(p))
    {
        Files::makePath(p);
    }

    if (!exists(p))
    {
        return "cannot recreate directory " + p;
    }

    if (const int m = mode(a, -1); m >= 0)
    {
        Files::setMode(p, m);
    }

    return {};
}

} // namespace updraft::uds
