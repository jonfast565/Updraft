#include "updraft/uds/Files.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace updraft::uds {

namespace fs = std::filesystem;
using base::Fs;

namespace {

bool fail(std::string *err, const std::string &why)
{
    if (err) *err = why;
    return false;
}

std::string errnoText() { return std::strerror(errno); }

fs::file_status linkStatus(const std::string &p)
{
    std::error_code ec;
    return fs::symlink_status(Fs::path(p), ec);
}
fs::file_status targetStatus(const std::string &p)
{
    std::error_code ec;
    return fs::status(Fs::path(p), ec);
}
bool isLink(const std::string &p) { return fs::is_symlink(linkStatus(p)); }
bool isDir(const std::string &p) { return fs::is_directory(targetStatus(p)); }
bool exists(const std::string &p) { return fs::exists(targetStatus(p)); }   // follows links: a dangling one is missing

// QDir::cleanPath: '/' separated, no empty or "." parts, ".." folded where it can be, no trailing '/'.
std::string cleanPath(std::string path)
{
#ifdef _WIN32
    for (char &c : path)
        if (c == '\\') c = '/';
#endif
    if (path.empty()) return path;
    const bool abs = path[0] == '/';
    std::vector<std::string> parts;
    for (const std::string &p : base::Text::split(path, '/')) {
        if (p.empty() || p == ".") continue;
        if (p == ".." && !parts.empty() && parts.back() != "..") { parts.pop_back(); continue; }
        if (p == ".." && abs && parts.empty()) continue;
        parts.push_back(p);
    }
    const std::string joined = base::Text::join(parts, "/");
    if (abs) return "/" + joined;
    return joined.empty() ? "." : joined;
}

// QFileInfo::path(): the folder part, "." when there is none.
std::string folderOf(const std::string &path)
{
    const std::size_t slash = path.rfind('/');
    if (slash == std::string::npos) return ".";
    return slash == 0 ? "/" : path.substr(0, slash);
}

std::string absoluteFolderOf(const std::string &path)
{
    std::error_code ec;
    const fs::path p = Fs::path(path);
    const std::string abs = p.is_absolute() ? path : Fs::utf8(fs::current_path(ec) / p);
    return folderOf(cleanPath(abs));
}

std::string canonical(const std::string &p)
{
    std::error_code ec;
    const fs::path c = fs::canonical(Fs::path(p), ec);
    return ec ? std::string() : Fs::utf8(c.generic_u8string());   // '/' on Windows too, as Fs::cleanPath writes it
}

int umaskMode()
{
#ifdef _WIN32
    return 0666;
#else
    const mode_t m = ::umask(0);
    ::umask(m);
    return 0666 & ~int(m);
#endif
}

// What QSaveFile did: write a sibling temp file, then rename it over the final name. A symlink at the name is written
// through to its target; an existing file's permissions are kept.
class AtomicFile {
public:
    explicit AtomicFile(const std::string &path) : m_final(resolve(path))
    {
        m_temp = m_final + ".tmp-" + std::to_string(std::random_device()());
        const int mode = Files::modeOf(m_final);
        m_mode = mode >= 0 ? mode : umaskMode();
#ifdef _WIN32
        m_out.open(Fs::path(m_temp), std::ios::binary | std::ios::trunc);
        m_open = bool(m_out);
#else
        m_fd = ::open(m_temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        m_open = m_fd >= 0;
        if (!m_open) m_why = errnoText();
#endif
    }
    ~AtomicFile() { cancel(); }
    AtomicFile(const AtomicFile &) = delete;
    AtomicFile &operator=(const AtomicFile &) = delete;

    bool isOpen() const { return m_open; }
    // QSaveFile's rule: an existing file this process may not write is not replaced behind its back.
    bool replacesReadOnly() const
    {
#ifdef _WIN32
        return exists(m_final) && (targetStatus(m_final).permissions() & fs::perms::owner_write) == fs::perms::none;
#else
        return exists(m_final) && ::access(m_final.c_str(), W_OK) != 0;
#endif
    }
    const std::string &finalPath() const { return m_final; }
    const std::string &why() const { return m_why; }
    void setMode(int mode) { m_mode = mode; }

    bool write(std::string_view data)
    {
#ifdef _WIN32
        m_out.write(data.data(), std::streamsize(data.size()));
        return bool(m_out);
#else
        for (std::size_t done = 0; done < data.size();) {
            const ssize_t n = ::write(m_fd, data.data() + done, data.size() - done);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { m_why = errnoText(); return false; }
            done += std::size_t(n);
        }
        return true;
#endif
    }

    bool commit()
    {
        if (!m_open) return false;
#ifdef _WIN32
        m_out.close();
        bool ok = bool(m_out);
#else
        bool ok = ::fchmod(m_fd, mode_t(m_mode)) == 0 && ::fsync(m_fd) == 0;
        if (!ok) m_why = errnoText();
        ok = ::close(m_fd) == 0 && ok;
        m_fd = -1;
#endif
        m_open = false;
        std::error_code ec;
        if (ok) fs::rename(Fs::path(m_temp), Fs::path(m_final), ec);
#ifdef _WIN32
        if (ok && !ec) Files::setMode(m_final, m_mode);
#endif
        if (ok && !ec) return true;
        if (ec) m_why = ec.message();
        fs::remove(Fs::path(m_temp), ec);
        return false;
    }

    void cancel()
    {
        if (!m_open) return;
#ifdef _WIN32
        m_out.close();
#else
        ::close(m_fd);
        m_fd = -1;
#endif
        m_open = false;
        std::error_code ec;
        fs::remove(Fs::path(m_temp), ec);
    }

private:
    static std::string resolve(const std::string &path)
    {
        if (!isLink(path)) return path;
        std::error_code ec;
        const fs::path target = fs::read_symlink(Fs::path(path), ec);
        if (ec) return path;
        return target.is_absolute() ? Fs::utf8(target) : cleanPath(folderOf(path) + "/" + Fs::utf8(target));
    }

    std::string m_final, m_temp, m_why;
    int m_mode = 0644;
    bool m_open = false;
#ifdef _WIN32
    std::ofstream m_out;
#else
    int m_fd = -1;
#endif
};

} // namespace

int Files::modeOf(const std::string &path)
{
    const fs::file_status s = targetStatus(path);
    return fs::exists(s) ? int(s.permissions() & fs::perms::all) : -1;
}

bool Files::setMode(const std::string &path, int mode)
{
    std::error_code ec;
    fs::permissions(Fs::path(path), fs::perms(mode) & fs::perms::all, fs::perm_options::replace, ec);
    return !ec;
}

bool Files::isInside(const std::string &child, const std::string &root)
{
    const std::string c = canonical(child), r = canonical(root);
    return !c.empty() && !r.empty() && c.rfind(r + "/", 0) == 0;
}

bool Files::existsAny(const std::string &path) { return Fs::existsAny(path); }
bool Files::isLink(const std::string &path) { return uds::isLink(path); }
bool Files::isDir(const std::string &path) { return uds::isDir(path); }
bool Files::exists(const std::string &path) { return uds::exists(path); }
bool Files::isFile(const std::string &path) { return fs::is_regular_file(targetStatus(path)); }
std::string Files::folderOf(const std::string &path) { return uds::folderOf(path); }
std::string Files::fileName(const std::string &path) { return path.substr(path.rfind('/') + 1); }

std::vector<std::string> Files::missingDirs(const std::string &dir)
{
    std::vector<std::string> chain;
    std::string cur = cleanPath(dir);
    while (!cur.empty() && !exists(cur)) {
        chain.insert(chain.begin(), cur);
        const std::string parent = folderOf(cur);
        if (parent == cur) break;
        cur = parent;
    }
    return chain;
}

bool Files::ensureParent(const std::string &path, std::string *err)
{
    const std::string parent = absoluteFolderOf(path);
    if (isDir(parent)) return true;
    std::error_code ec;
    fs::create_directories(Fs::path(parent), ec);
    if (!ec && isDir(parent)) return true;
    return fail(err, "cannot create directory " + parent);
}

bool Files::removeFileOrLink(const std::string &path)
{
    if (!isLink(path) && !fs::is_regular_file(targetStatus(path))) return false;
    std::error_code ec;
    return fs::remove(Fs::path(path), ec) && !ec;
}

bool Files::copyFile(const std::string &from, const std::string &to, std::string *err)
{
    if (!ensureParent(to, err)) return false;
    std::error_code ec;
    if (existsAny(to)) fs::remove(Fs::path(to), ec);
    fs::copy_file(Fs::path(from), Fs::path(to), fs::copy_options::overwrite_existing, ec);
    if (ec) return fail(err, "cannot copy " + from + " to " + to + ": " + ec.message());
    setMode(to, modeOf(from));
    return true;
}

bool Files::syncFile(const std::string &path, std::string *err)
{
#ifdef _WIN32
    // untested: lives behind the Windows build
    const HANDLE h = CreateFileW(Fs::path(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return fail(err, "cannot open " + path + " to sync it");
    const bool ok = FlushFileBuffers(h) != 0;
    CloseHandle(h);
    return ok || fail(err, "cannot sync " + path);
#else
    const auto syncFd = [](const std::string &p, bool full) {
        const int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
#ifdef __APPLE__
        // plain fsync() on macOS does not reach the platter/NAND; F_FULLFSYNC does
        const bool ok = full ? ::fcntl(fd, F_FULLFSYNC) == 0 || ::fsync(fd) == 0 : ::fsync(fd) == 0;
#else
        (void)full;
        const bool ok = ::fsync(fd) == 0;
#endif
        ::close(fd);
        return ok;
    };
    if (!syncFd(path, true)) return fail(err, "cannot sync " + path);
    syncFd(absoluteFolderOf(path), false);   // best effort: make the directory entry durable too
    return true;
#endif
}

bool Files::copyFileDurable(const std::string &from, const std::string &to, std::string *err)
{
    return copyFile(from, to, err) && syncFile(to, err);
}

bool Files::copyTree(const std::string &from, const std::string &to, std::string *err)
{
    if (isLink(from) || fs::is_regular_file(targetStatus(from))) return copyFile(from, to, err);
    if (!isDir(from)) return fail(err, "cannot copy " + from + ": no such file or directory");
    std::error_code ec;
    fs::create_directories(Fs::path(to), ec);
    if (!isDir(to)) return fail(err, "cannot create " + to);
    for (fs::directory_iterator it(Fs::path(from), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = Fs::utf8(it->path().filename());
        if (!copyTree(from + "/" + name, to + "/" + name, err)) return false;
    }
    setMode(to, modeOf(from));
    return true;
}

bool Files::removeTree(const std::string &path, std::string *err)
{
    std::error_code ec;
    if (isLink(path) || fs::is_regular_file(targetStatus(path))) {
        if (!fs::remove(Fs::path(path), ec) || ec) return fail(err, "cannot remove " + path);
        return true;
    }
    if (!exists(path)) return true;
    // Make sure read-only directories can be emptied (restored from backup with their old mode afterwards).
    setMode(path, modeOf(path) | 0700);
    fs::remove_all(Fs::path(path), ec);
    if (ec || existsAny(path)) return fail(err, "cannot remove directory " + path);
    return true;
}

bool Files::moveTree(const std::string &from, const std::string &to, std::string *err)
{
    if (!existsAny(from)) return fail(err, "cannot move " + from + ": no such file or directory");
    if (!ensureParent(to, err)) return false;
    std::error_code ec;
    if (!existsAny(to)) {   // a rename never replaces what is there; that goes through the copy below
        fs::rename(Fs::path(from), Fs::path(to), ec);
        if (!ec) return true;
    }
    // Different volumes (backup dir vs. install dir): copy, then remove the source.
    if (!copyTree(from, to, err)) return false;
    return removeTree(from, err);
}

bool Files::installFile(const std::string &src, const std::string &dest, const std::string &expectedSha256, int mode,
                        std::string *err, const std::function<void(std::int64_t)> &onChunk)
{
    if (isDir(src)) return fail(err, "cannot read " + src + ": file to open is a directory");
    std::ifstream in(Fs::path(src), std::ios::binary);
    if (!in) return fail(err, "cannot read " + src + ": " + errnoText());
    if (!ensureParent(dest, err)) return false;
    AtomicFile out(dest);
    if (out.replacesReadOnly()) return fail(err, "cannot write " + dest + ": Existing file " + out.finalPath() + " is not writable");
    if (!out.isOpen()) return fail(err, "cannot write " + dest + ": " + out.why());
    base::Sha256 h;
    std::string buf(std::size_t(1) << 20, '\0');
    while (in) {
        in.read(buf.data(), std::streamsize(buf.size()));
        const std::streamsize n = in.gcount();
        if (n <= 0) break;
        const std::string_view chunk(buf.data(), std::size_t(n));
        h.add(chunk);
        if (!out.write(chunk)) return fail(err, "write failed for " + dest + ": " + out.why());
        if (onChunk) onChunk(n);
    }
    if (in.bad()) return fail(err, "read failed for " + src);
    if (!expectedSha256.empty() && base::Crypto::toHex(h.finish()) != expectedSha256)
        return fail(err, "payload file " + src + " does not match its recorded checksum");
    out.setMode(mode >= 0 ? mode : (std::max(modeOf(src), 0) | 0200));
    if (!out.commit()) return fail(err, "cannot finalize " + dest + ": " + out.why());
    return true;
}

bool Files::onlyParkedFiles(const std::string &dir)
{
#ifdef _WIN32
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(Fs::path(dir), ec), end; !ec && it != end; it.increment(ec))
        if (!it->is_directory(ec) && Fs::utf8(it->path().filename()).find(".updraft-old-") == std::string::npos) return false;
    return !ec;
#else
    (void)dir;
    return false;
#endif
}

bool Files::deleteAtReboot(const std::string &path)
{
#ifdef _WIN32
    return MoveFileExW(Fs::path(path).make_preferred().c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT) != 0;
#else
    (void)path;
    return false;
#endif
}

std::string Files::readLink(const std::string &path)
{
#ifdef _WIN32
    std::error_code ec;
    const fs::path t = fs::read_symlink(Fs::path(path), ec);
    return ec ? std::string() : Fs::utf8(t);
#else
    std::string buf(4096, '\0');
    const ssize_t n = ::readlink(path.c_str(), buf.data(), buf.size());
    return n > 0 ? buf.substr(0, std::size_t(n)) : std::string();
#endif
}

bool Files::makeSymlink(const std::string &target, const std::string &linkPath, std::string *err)
{
#ifdef _WIN32
    (void)target;
    (void)linkPath;
    return fail(err, "symlinks are not supported on this platform");
#else
    if (::symlink(target.c_str(), linkPath.c_str()) == 0) return true;
    return fail(err, "cannot create symlink " + linkPath + " -> " + target);
#endif
}

bool Files::writeFile(const std::string &path, std::string_view data, int keepMode, std::string *err)
{
    if (!ensureParent(path, err)) return false;
    AtomicFile f(path);
    if (f.replacesReadOnly()) return fail(err, "cannot write " + path + ": Existing file " + f.finalPath() + " is not writable");
    if (!f.isOpen()) return fail(err, "cannot write " + path + ": " + f.why());
    if (keepMode >= 0) f.setMode(keepMode);
    if (!f.write(data) || !f.commit()) return fail(err, "cannot write " + path + ": " + f.why());
    return true;
}

bool Files::readFileLimited(const std::string &path, std::int64_t maxBytes, std::string *out, std::string *err)
{
    if (isDir(path)) return fail(err, "cannot read " + path + ": file to open is a directory");
    std::ifstream f(Fs::path(path), std::ios::binary);
    if (!f) return fail(err, "cannot read " + path + ": " + errnoText());
    std::error_code ec;
    const auto size = fs::file_size(Fs::path(path), ec);
    const auto tooBig = [&] { return fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes"); };
    if (!ec && std::int64_t(size) > maxBytes) return tooBig();
    // read to the end, not to the stat size: /proc and pipes report 0
    out->clear();
    std::string buf(64 * 1024, '\0');
    while (f) {
        f.read(buf.data(), std::streamsize(buf.size()));
        out->append(buf.data(), std::size_t(f.gcount()));
        if (std::int64_t(out->size()) > maxBytes) return tooBig();
    }
    if (f.bad()) return fail(err, "cannot read " + path);
    return true;
}

} // namespace updraft::uds
