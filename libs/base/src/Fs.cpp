#include "updraft/base/Fs.h"
#include <vector>
#include <cctype>
#include <algorithm>

#include <filesystem>
#include <fstream>
#include <random>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace updraft::base {

namespace {

// Writes the temp file for writeFileAtomic: flushed to disk, with the permissions of the file it replaces (else as
// Fs::Access says), so replacing a private file never widens it.
class TempFile {
public:
#ifdef _WIN32
    static bool write(const fs::path &tmp, const fs::path &, std::string_view data, Fs::Access)
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        out.flush();
        return bool(out);
    }
#else
    static bool write(const fs::path &tmp, const fs::path &target, std::string_view data, Fs::Access access)
    {
        struct stat st {};
        const bool exists = ::stat(target.c_str(), &st) == 0;
        // a new shared file gets 0666 less the umask from open() itself; otherwise the mode is set exactly
        const bool byUmask = !exists && access == Fs::Access::KeepOrShared;
        const mode_t mode = access == Fs::Access::Private ? 0600 : exists ? (st.st_mode & 07777) : byUmask ? 0666 : 0600;
        const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
        if (fd < 0) return false;
        bool ok = byUmask || ::fchmod(fd, mode) == 0;   // the umask may have narrowed an exact mode
        for (std::size_t done = 0; ok && done < data.size();) {
            const ssize_t n = ::write(fd, data.data() + done, data.size() - done);
            if (n < 0 && errno == EINTR) continue;
            ok = n > 0;
            if (ok) done += static_cast<std::size_t>(n);
        }
        ok = ok && ::fsync(fd) == 0;
        return ::close(fd) == 0 && ok;
    }
#endif
};

fs::path utf8Path(const std::string &p) { return Fs::path(p); }
bool fail(std::string *err, std::string why)
{
    if (err) *err = std::move(why);
    return false;
}
} // namespace

fs::path Fs::path(const std::string &utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

std::string Fs::utf8(const fs::path &p)
{
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

bool Fs::existsAny(const std::string &path)
{
    std::error_code ec;
    return fs::symlink_status(utf8Path(path), ec).type() != fs::file_type::not_found && !ec;
}

std::optional<std::string> Fs::readFile(const std::string &path, std::size_t maxBytes, std::string *err)
{
    std::ifstream in(utf8Path(path), std::ios::binary);
    if (!in) { fail(err, "cannot open " + path); return std::nullopt; }
    std::string data;
    char buf[65536];
    while (in.read(buf, sizeof buf) || in.gcount() > 0) {
        data.append(buf, static_cast<std::size_t>(in.gcount()));
        if (data.size() > maxBytes) { fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes"); return std::nullopt; }
    }
    if (in.bad()) { fail(err, "cannot read " + path); return std::nullopt; }
    return data;
}

std::optional<std::string> Fs::readPrefix(const std::string &path, std::size_t n)
{
    std::ifstream in(utf8Path(path), std::ios::binary);
    if (!in) return std::nullopt;
    std::string s(n, '\0');
    in.read(s.data(), static_cast<std::streamsize>(n));
    if (in.bad()) return std::nullopt;
    s.resize(static_cast<std::size_t>(in.gcount()));
    return s;
}

bool Fs::writeFileAtomic(const std::string &path, std::string_view data, std::string *err)
{
    return writeFileAtomic(path, data, Access::KeepOrPrivate, err);
}

bool Fs::writeFileAtomic(const std::string &path, std::string_view data, Access access, std::string *err)
{
    const fs::path target = utf8Path(path);
    std::random_device rd;
    fs::path tmp = target;
    tmp += ".tmp-" + std::to_string(rd());
    if (!TempFile::write(tmp, target, data, access)) {
        std::error_code ec;
        fs::remove(tmp, ec);
        return fail(err, "cannot write " + tmp.string());
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return fail(err, "cannot replace " + path);
    }
    return true;
}

bool Fs::makeDirs(const std::string &dir, std::string *err)
{
    std::error_code ec;
    fs::create_directories(utf8Path(dir), ec);
    if (ec) return fail(err, "cannot create " + dir + ": " + ec.message());
    return true;
}

ScratchDir::ScratchDir()
{
    std::error_code ec;
    const fs::path base = fs::temp_directory_path(ec);
    if (ec) return;
    std::random_device rd;
    for (int attempt = 0; attempt < 16; ++attempt) {
        const fs::path dir = base / ("updraft-" + std::to_string(rd()) + "-" + std::to_string(rd()));
        if (!fs::create_directory(dir, ec) || ec) continue;   // false: someone else's; try another name
        fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace, ec);
        m_path = Fs::utf8(dir);
        return;
    }
}

ScratchDir::~ScratchDir()
{
    if (m_path.empty()) return;
    std::error_code ec;
    fs::remove_all(Fs::path(m_path), ec);
}

bool Fs::remove(const std::string &path)
{
    std::error_code ec;
    const fs::path p = Fs::path(path);
    if (fs::is_directory(fs::symlink_status(p, ec))) return false;
    fs::remove(p, ec);
    return !existsAny(path);
}

bool Fs::removeTree(const std::string &path)
{
    std::error_code ec;
    fs::remove_all(Fs::path(path), ec);
    return !existsAny(path);
}

std::int64_t Fs::freeBytes(const std::string &dir)
{
    std::error_code ec;
    fs::path d = Fs::path(dir);
    while (!d.empty() && !fs::exists(d, ec)) {
        const fs::path up = d.parent_path();
        if (up == d) break;
        d = up;
    }
    if (d.empty()) d = fs::current_path(ec).root_path();
    const fs::space_info s = fs::space(d, ec);
    return ec ? -1 : std::int64_t(s.available);
}

std::string Fs::cleanPath(std::string_view in)
{
    if (in.empty()) return {};
    std::string p(in);
#ifdef _WIN32
    std::replace(p.begin(), p.end(), '\\', '/');
    const bool unc = p.size() > 1 && p[0] == '/' && p[1] == '/';
#else
    const bool unc = false;
#endif
    // the root: "/", "//" (UNC on Windows), or "C:/"; then segments
    std::string root;
    std::size_t i = 0;
    if (unc) { root = "//"; i = 2; }
    else if (p[0] == '/') { root = "/"; i = 1; }
#ifdef _WIN32
    else if (p.size() > 1 && p[1] == ':' && std::isalpha(static_cast<unsigned char>(p[0]))) {
        root = p.substr(0, 2);
        i = 2;
        if (p.size() > 2 && p[2] == '/') { root += '/'; i = 3; }
    }
#endif
    std::vector<std::string> parts;
    while (i <= p.size()) {
        const std::size_t slash = std::min(p.find('/', i), p.size());
        const std::string seg = p.substr(i, slash - i);
        i = slash + 1;
        if (seg.empty() || seg == ".") continue;
        if (seg == "..") {
            if (!parts.empty() && parts.back() != "..") { parts.pop_back(); continue; }   // else kept, as Qt kept it ("/..")
        }
        parts.push_back(seg);
    }
    std::string out = root;
    for (std::size_t k = 0; k < parts.size(); ++k) out += (k ? "/" : "") + parts[k];
    if (out.empty()) return ".";
    return out;
}

std::string Fs::absolutePath(std::string_view in)
{
    const std::filesystem::path given = path(std::string(in));
    if (given.is_absolute()) return cleanPath(in);
    std::error_code ec;
    return cleanPath(utf8(std::filesystem::current_path(ec)) + "/" + std::string(in));
}

} // namespace updraft::base
