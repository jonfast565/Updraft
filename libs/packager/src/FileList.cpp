#include "FileList.h"

#include "Archive.h"

#include "updraft/base/Fs.h"
#include "updraft/packager/FileName.h"

namespace updraft::packager
{

using base::Fs;
using installers::PackedFile;
namespace fs = std::filesystem;

std::string FileList::read(const Finding& found)
{
    m_files.clear();
    m_root = Fs::path(found.path);

    if (found.in(Finding::Kind::Folder))
    {
        return readFolder(m_root);
    }

    const std::string name = FileName::plain(Fs::utf8(m_root.filename()));

    return addFile(m_root, name.empty() ? "file" : name, found.in(Finding::Kind::Program));
}

std::string FileList::readFolder(const fs::path& folder)
{
    std::error_code ec;

    for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
    {
        if (m_cancelled && m_cancelled())
        {
            return "cancelled";
        }

        if (Archive::isLitter(Fs::utf8(it->path().filename())))
        {
            it.disable_recursion_pending();
            continue;
        }

        const std::string path = Fs::utf8(it->path().lexically_relative(m_root).generic_u8string());
        if (std::string why = add(*it, path); !why.empty())
        {
            return why;
        }
    }

    return ec ? "it cannot be read: " + ec.message() : std::string();
}

std::string FileList::add(const fs::directory_entry& entry, const std::string& path)
{
    std::error_code ec;

    if (path.find_first_of("\r\n") != std::string::npos)
    {
        return "a file has a line break in its name: " + path;
    }

    if (entry.is_symlink(ec))
    {
        return addLink(entry.path(), path);
    }

    if (entry.is_directory(ec))
    {
        m_files.push_back(PackedFile::folder(path));
        return {};
    }

    return entry.is_regular_file(ec) ? addFile(entry.path(), path, false) : path + " is neither a file nor a folder";
}

std::string FileList::addLink(const fs::path& link, const std::string& path)
{
    std::error_code ec;
    const fs::path target = fs::read_symlink(link, ec);

    const fs::path at = (link.parent_path().lexically_relative(m_root) / target).lexically_normal();
    if (ec || target.is_absolute() || (!at.empty() && *at.begin() == ".."))
    {
        return "it holds a link that leads out of it: " + path;
    }

    m_files.push_back(PackedFile::link(path, Fs::utf8(target)));
    return {};
}

std::string FileList::addFile(const fs::path& file, const std::string& path, bool isProgram)
{
    std::error_code ec;
    const auto size = std::int64_t(fs::file_size(file, ec));

    if (ec)
    {
        return "cannot read " + path + ": " + ec.message();
    }

    // Windows knows no such right, and a download has lost it
    const std::string start = Fs::readPrefix(file.string(), 4).value_or("");
    const bool isElf = start == "\x7f"
                                "ELF";
    const bool runs = isProgram || isElf || start.starts_with("#!") || Fs::ownerCanExecute(file, fs::status(file, ec));

    m_files.push_back(PackedFile::onDisk(path, Fs::utf8(file), size, runs ? 0755 : 0644));
    return {};
}

} // namespace updraft::packager
