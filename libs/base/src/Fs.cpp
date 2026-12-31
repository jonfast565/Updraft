#include "updraft/base/Fs.h"

#include "system/FileCalls.h"
#include "system/SystemCalls.h"
#include "TempFile.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <random>
#include <vector>

namespace fs = std::filesystem;

namespace updraft::base
{

namespace
{

#ifdef _WIN32
constexpr bool kWindows = true;
#else
constexpr bool kWindows = false;
#endif

}

fs::path Fs::utf8Path(const std::string& p)
{
    return Fs::path(p);
}

bool Fs::fail(std::string* err, std::string why)
{
    if (err)
    {
        *err = std::move(why);
    }

    return false;
}

fs::path Fs::path(const std::string& utf8)
{
    return SystemCalls::here().files().path(utf8);
}

std::string Fs::utf8(const fs::path& p)
{
    return SystemCalls::here().files().utf8(p);
}

bool Fs::isAbsolute(const std::string& p)
{
    return path(p).has_root_directory();
}

bool Fs::ownerCanExecute(const fs::path& p, const fs::file_status& st)
{
    if (!kWindows)
    {
        return (st.permissions() & fs::perms::owner_exec) != fs::perms::none;
    }

    const std::string ext = Text::lower(utf8(p.extension()));

    return ext == ".exe" || ext == ".com" || ext == ".bat" || ext == ".cmd" || ext == ".ps1";
}

bool Fs::existsAny(const std::string& path)
{
    std::error_code ec;

    return fs::symlink_status(utf8Path(path), ec).type() != fs::file_type::not_found && !ec;
}

std::optional<std::string> Fs::readFile(const std::string& path, std::size_t maxBytes, std::string* err)
{
    return SystemCalls::here().files().read(path, maxBytes, err);
}

std::optional<std::string> Fs::readRegular(const std::string& path, std::size_t maxBytes, std::string* err)
{
    return SystemCalls::here().files().readRegular(path, maxBytes, err);
}

std::optional<std::string> Fs::readPrefix(const std::string& path, std::size_t n)
{
    return SystemCalls::here().files().readPrefix(path, n);
}

bool Fs::writeFileAtomic(const std::string& path, std::string_view data, std::string* err)
{
    return writeFileAtomic(path, data, Access::KeepOrPrivate, err);
}

bool Fs::writeFileAtomic(const std::string& path, std::string_view data, Access access, std::string* err)
{
    const fs::path target = utf8Path(path);
    std::random_device rd;
    fs::path tmp = target;
    tmp += ".tmp-" + std::to_string(rd());

    if (!TempFile::write(tmp, target, data, access))
    {
        std::error_code ec;

        fs::remove(tmp, ec);
        return fail(err, "cannot write " + tmp.string());
    }

    std::error_code ec;

    SystemCalls::here().files().replace(tmp, target, ec);

    if (ec)
    {
        const std::string why = ec.message();

        fs::remove(tmp, ec);
        return fail(err, "cannot replace " + path + ": " + why);
    }

    return true;
}

bool Fs::makeDirs(const std::string& dir, std::string* err)
{
    std::error_code ec;

    fs::create_directories(utf8Path(dir), ec);

    if (ec)
    {
        return fail(err, "cannot create " + dir + ": " + ec.message());
    }

    return true;
}

bool Fs::remove(const std::string& path)
{
    std::error_code ec;
    const fs::path text = Fs::path(path);

    if (fs::is_directory(fs::symlink_status(text, ec)))
    {
        return false;
    }

    fs::remove(text, ec);
    return !existsAny(path);
}

bool Fs::removeTree(const std::string& path)
{
    std::error_code ec;

    fs::remove_all(Fs::path(path), ec);
    return !existsAny(path);
}

// `dir`, or the nearest parent that exists, so a folder not made yet still names its volume.
std::filesystem::path Fs::existingParent(const std::string& dir)
{
    std::error_code ec;
    fs::path path = Fs::path(dir);

    while (!path.empty() && !fs::exists(path, ec))
    {
        const fs::path up = path.parent_path();

        if (up == path)
        {
            break;
        }

        path = up;
    }

    if (path.empty())
    {
        path = fs::current_path(ec).root_path();
    }

    return path;
}

std::int64_t Fs::freeBytes(const std::string& dir)
{
    std::error_code ec;
    const fs::space_info space = fs::space(existingParent(dir), ec);

    return ec ? -1 : std::int64_t(space.available);
}

std::string Fs::cleanPath(std::string_view in)
{
    if (in.empty())
    {
        return {};
    }

    std::string text(in);

    if (kWindows)
    {
        std::replace(text.begin(), text.end(), '\\', '/');
    }

    // "//server..."; a bare "//" is the root
    const bool unc = kWindows && text.size() > 2 && text[0] == '/' && text[1] == '/' && text[2] != '/';

    // the root, then segments
    std::size_t start = 0;
    std::string root = rootOf(text, unc, &start);
    const std::vector<std::string> parts = cleanSegments(text, start);

    if (unc && parts.empty())
    {
        root = "/"; // "//server/.." names no server: the root
    }

    // a relative name that would read as a drive ("./a:x") keeps its "./"
    const bool driveLike = kWindows && root.empty() && !parts.empty() && parts[0].size() > 1 && parts[0][1] == ':' &&
                           std::isalpha(static_cast<unsigned char>(parts[0][0]));
    if (driveLike)
    {
        root = "./";
    }

    std::string out = root;

    for (std::size_t k = 0; k < parts.size(); ++k)
    {
        out += (k ? "/" : "") + parts[k];
    }

    if (out.empty())
    {
        return ".";
    }

    return out;
}

// "/", "//" (UNC on Windows), or "C:/"; "" for a relative path. `*start` is where the segments begin.
std::string Fs::cleanFromRoot(std::string_view path)
{
    std::string clean = cleanPath(path);

    while (clean.starts_with("/../"))
    {
        clean.erase(0, 3);
    }

    return clean == "/.." ? "/" : clean;
}

std::string Fs::folderOf(const std::string& path)
{
    const std::size_t slash = path.rfind('/');

    if (slash == std::string::npos)
    {
        return ".";
    }

    return slash == 0 ? "/" : path.substr(0, slash);
}

std::string Fs::rootOf(const std::string& text, bool isUnc, std::size_t* start)
{
    if (isUnc)
    {
        *start = 2;

        return "//";
    }

    if (text[0] == '/')
    {
        *start = 1;

        return "/";
    }

    const bool hasDrive =
        kWindows && text.size() > 1 && text[1] == ':' && std::isalpha(static_cast<unsigned char>(text[0]));

    if (hasDrive && text.size() > 2 && text[2] == '/')
    {
        *start = 3;

        return text.substr(0, 3);
    }

    if (hasDrive)
    {
        *start = 2;

        return text.substr(0, 2);
    }

    *start = 0;

    return {};
}

std::vector<std::string> Fs::cleanSegments(const std::string& text, std::size_t start)
{
    std::vector<std::string> parts;

    std::size_t i = start;
    while (i <= text.size())
    {
        const std::size_t slash = std::min(text.find('/', i), text.size());
        const std::string segment = text.substr(i, slash - i);

        i = slash + 1;

        if (segment.empty() || segment == ".")
        {
            continue;
        }

        if (segment == ".." && !parts.empty() && parts.back() != "..")
        {
            parts.pop_back();
            continue;
        } // else kept, as Qt kept it ("/..")

        parts.push_back(segment);
    }

    return parts;
}

std::string Fs::absolutePath(std::string_view in)
{
    const std::filesystem::path given = path(std::string(in));
    std::error_code ec;

    // as the system reads it (GetFullPathNameW): "/x" on the current drive, ".." above a root and trailing dots dropped
    const std::filesystem::path full = kWindows ? std::filesystem::absolute(given, ec) : std::filesystem::path();
    if (kWindows && !ec)
    {
        std::string out = cleanPath(utf8(full));

        if (out.size() > 1 && out[1] == ':')
        {
            out[0] = char(std::toupper(static_cast<unsigned char>(out[0]))); // "C:", as Windows writes it
        }

        return out;
    }

    if (given.is_absolute())
    {
        return cleanPath(in);
    }

    const std::filesystem::path cwd = std::filesystem::current_path(ec);

    return cleanPath(utf8(cwd) + "/" + std::string(in));
}

} // namespace updraft::base
