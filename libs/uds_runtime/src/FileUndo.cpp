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
    const std::string text = str(a, "path");
    if (Files::existsAny(text) && !Files::removeFileOrLink(text) && !isRealDir(text))
    {
        return "cannot remove " + text;
    }

    return {};
}

std::string FileUndo::removeDir(const base::Json& a)
{
    const std::string text = str(a, "path");
    std::error_code ec;
    if (isRealDir(text) && fs::is_empty(base::Fs::path(text), ec))
    {
        Files::removeEmptyDir(text); // non-empty: leave user data
    }

    return {};
}

std::string FileUndo::restoreFile(const base::Json& a)
{
    const std::string text = str(a, "path");
    const std::string otherText = str(a, "backup");

    // Backups are written before their journal row and deleted only after a fully successful rollback, so a
    // missing backup for an entry that is not yet "undone" means the original content is lost.
    if (!exists(otherText))
    {
        return "backup " + otherText + " is missing; the original content of " + text + " cannot be restored";
    }

    std::string err;
    if (!Files::copyFile(otherText, text, &err))
    {
        return err;
    }

    if (const int currentMode = mode(a, -1); currentMode >= 0)
    {
        Files::setMode(text, currentMode);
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
    const std::string text = str(a, "path");
    if (exists(text) && !Files::setMode(text, mode(a, 0)))
    {
        return "cannot restore permissions of " + text;
    }

    return {};
}

std::string FileUndo::restoreSymlink(const base::Json& a)
{
    const std::string text = str(a, "path");
    std::string err;

    if (Files::existsAny(text))
    {
        return {};
    }

    if (!Files::ensureParent(text, &err))
    {
        return err;
    }

    return Files::makeSymlink(str(a, "target"), text, &err) ? std::string() : err;
}

std::string FileUndo::makeDir(const base::Json& a)
{
    const std::string text = str(a, "path");

    if (!exists(text))
    {
        Files::makePath(text);
    }

    if (!exists(text))
    {
        return "cannot recreate directory " + text;
    }

    if (const int currentMode = mode(a, -1); currentMode >= 0)
    {
        Files::setMode(text, currentMode);
    }

    return {};
}

} // namespace updraft::uds
