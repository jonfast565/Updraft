#include "Payload.h"

#include "Archive.h"

#include "updraft/base/Fs.h"
#include "updraft/packager/FileName.h"

#include <filesystem>

namespace updraft::packager
{

using base::Fs;
namespace fs = std::filesystem;

std::string Payload::gather(const Finding& found, const std::string& folder, std::string* file,
                            const std::function<bool()>& cancelled)
{
    file->clear();

    if (found.in(Finding::Kind::Folder))
    {
        return gatherFolder(found.path, folder, cancelled);
    }

    *file = FileName::plain(Fs::utf8(Fs::path(found.path).filename()));

    if (file->empty())
    {
        *file = "file";
    }

    return copy(found.path, folder + "/" + *file);
}

std::string Payload::copy(const std::string& from, const std::string& to)
{
    std::error_code ec;

    fs::copy_file(Fs::path(from), Fs::path(to), ec);
    return ec ? "cannot copy " + Fs::utf8(Fs::path(from).filename()) + ": " + ec.message() : std::string();
}

std::string Payload::gatherFolder(const std::string& from, const std::string& to,
                                  const std::function<bool()>& cancelled)
{
    std::error_code ec;

    for (fs::recursive_directory_iterator it(Fs::path(from), ec), end; !ec && it != end; it.increment(ec))
    {
        if (cancelled && cancelled())
        {
            return "cancelled";
        }

        const std::string name = Fs::utf8(it->path().filename());

        const bool isLitter = Archive::isLitter(name);

        if (isLitter && !it->is_symlink(ec) && it->is_directory(ec))
        {
            it.disable_recursion_pending();
        }

        if (isLitter)
        {
            continue;
        }

        const std::string target = to + "/" + Fs::utf8(it->path().lexically_relative(Fs::path(from)));

        if (it->is_symlink(ec))
        {
            return "it holds a link (" + name + "), which a package can't carry";
        }

        const std::string why = it->is_directory(ec) ? (Fs::makeDirs(target) ? "" : "cannot create " + target)
                                                     : copy(Fs::utf8(it->path()), target);
        if (!why.empty())
        {
            return why;
        }
    }

    return ec ? "it cannot be read: " + ec.message() : std::string();
}

} // namespace updraft::packager
