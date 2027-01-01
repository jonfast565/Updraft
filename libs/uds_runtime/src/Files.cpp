#include "updraft/uds/Files.h"

#include "AtomicFile.h"
#include "updraft/base/Place.h"
#include "system/Disk.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/TrustedPath.h"

#include <algorithm>
#include <filesystem>

namespace updraft::uds
{

using base::Place;

namespace fs = std::filesystem;
using base::Fs;

namespace
{

bool isDir(const std::string& p)
{
    return fs::is_directory(AtomicFile::targetStatus(p));
}

}

bool Files::fail(std::string* err, const std::string& why)
{
    if (err)
    {
        *err = why;
    }

    return false;
}

std::string Files::absoluteFolderOf(const std::string& path)
{
    std::error_code ec;
    const fs::path text = Fs::path(path);
    const std::string abs = text.is_absolute() ? path : Fs::utf8(fs::current_path(ec) / text);

    return base::Fs::folderOf(base::Fs::cleanFromRoot(abs));
}

std::string Files::canonical(const std::string& p)
{
    std::error_code ec;
    const fs::path canonical = fs::canonical(Fs::path(p), ec);

    return ec ? std::string()
              : Fs::utf8(canonical.generic_u8string()); // '/' on Windows too, as Fs::cleanPath writes it
}

int Files::modeOf(const std::string& path)
{
    const fs::file_status targetStatus = AtomicFile::targetStatus(path);

    return fs::exists(targetStatus) ? int(targetStatus.permissions() & fs::perms::all) : -1;
}

bool Files::setMode(const std::string& path, int mode)
{
    return Disk::here().setMode(path, mode);
}

bool Files::isInside(const std::string& child, const std::string& root)
{
    const std::string text = canonical(child);
    const std::string currentCanonical = canonical(root);

    return !text.empty() && !currentCanonical.empty() && text.rfind(currentCanonical + "/", 0) == 0;
}

bool Files::existsAny(const std::string& path)
{
    return Fs::existsAny(path);
}

bool Files::isLink(const std::string& path)
{
    return AtomicFile::isLink(path);
}

bool Files::isDir(const std::string& path)
{
    return uds::isDir(path);
}

bool Files::exists(const std::string& path)
{
    return AtomicFile::exists(path);
}

bool Files::isFile(const std::string& path)
{
    return fs::is_regular_file(AtomicFile::targetStatus(path));
}

std::string Files::folderOf(const std::string& path)
{
    return base::Fs::folderOf(path);
}

std::string Files::fileName(const std::string& path)
{
    return path.substr(path.rfind('/') + 1);
}

std::vector<std::string> Files::missingDirs(const std::string& dir)
{
    std::vector<std::string> chain;

    std::string cur = base::Fs::cleanFromRoot(dir);
    while (!cur.empty() && !exists(cur))
    {
        chain.insert(chain.begin(), cur);

        const std::string parent = folderOf(cur);

        if (parent == cur)
        {
            break;
        }

        cur = parent;
    }

    return chain;
}

bool Files::ensureParent(const std::string& path, std::string* err)
{
    const std::string parent = absoluteFolderOf(path);

    if (isDir(parent))
    {
        return true;
    }

    if (makePath(parent) && isDir(parent))
    {
        return true;
    }

    return fail(err, "cannot create directory " + parent);
}

bool Files::makePath(const std::string& dir)
{
    return Disk::here().makePath(dir);
}

bool Files::removeEmptyDir(const std::string& dir)
{
    return Disk::here().removeEmptyDir(dir);
}

bool Files::rename(const std::string& from, const std::string& to)
{
    if (exists(to))
    {
        return false;
    }

    return renameOver(from, to, nullptr);
}

bool Files::renameOver(const std::string& from, const std::string& to, std::string* err)
{
    return Disk::here().renameOver(from, to, err);
}

bool Files::removeFileOrLink(const std::string& path)
{
    return Disk::here().removeFileOrLink(path);
}

bool Files::copyFile(const std::string& from, const std::string& to, std::string* err)
{
    return Disk::here().copy(from, to, false, err);
}

bool Files::copyRootOwned(const std::string& from, const std::string& to, std::string* err)
{
    return Disk::here().copy(from, to, true, err);
}

bool Files::syncFile(const std::string& path, std::string* err)
{
    return Disk::here().syncFile(path, err);
}

bool Files::copyFileDurable(const std::string& from, const std::string& to, std::string* err)
{
    return copyFile(from, to, err) && syncFile(to, err);
}

std::vector<std::string> Files::list(const std::string& dir, bool* ok)
{
    return Disk::here().list(dir, ok);
}

bool Files::copyTree(const std::string& from, const std::string& to, std::string* err)
{
    // a link stays a link: its target may be anything, also what only root may read
    if (isLink(from))
    {
        const std::string target = readLink(from); // before anything goes: `to` may be the same link

        if (target.empty())
        {
            return fail(err, "cannot read the link " + from);
        }

        return ensureParent(to, err) && (!existsAny(to) || removeTree(to, err)) && makeSymlink(target, to, err);
    }

    if (fs::is_regular_file(AtomicFile::targetStatus(from)))
    {
        return copyFile(from, to, err);
    }

    if (!isDir(from))
    {
        return fail(err, "cannot copy " + from + ": no such file or directory");
    }

    if (!makePath(to) || !isDir(to))
    {
        return fail(err, "cannot create " + to);
    }

    bool ok = false;

    for (const std::string& name : list(from, &ok))
    {
        if (!copyTree(from + "/" + name, to + "/" + name, err))
        {
            return false;
        }
    }

    if (!ok)
    {
        return fail(err, "cannot read " + from);
    }

    setMode(to, modeOf(from) & (Place::guarded() ? 0777 : 07777));
    return true;
}

bool Files::removeTree(const std::string& path, std::string* err)
{
    if (isLink(path) || fs::is_regular_file(AtomicFile::targetStatus(path)))
    {
        return removeFileOrLink(path) || fail(err, "cannot remove " + path);
    }

    if (!exists(path))
    {
        return true;
    }

    // Make sure read-only directories can be emptied (restored from backup with their old mode afterwards).
    setMode(path, modeOf(path) | 0700);

    if (!Disk::here().removeFolder(path, err))
    {
        return false;
    }

    if (existsAny(path))
    {
        return fail(err, "cannot remove directory " + path);
    }

    return true;
}

bool Files::moveTree(const std::string& from, const std::string& to, std::string* err)
{
    if (!existsAny(from))
    {
        return fail(err, "cannot move " + from + ": no such file or directory");
    }

    if (Fs::absolutePath(from) == Fs::absolutePath(to))
    {
        return true; // it is there already; below, the source would go
    }

    if (!ensureParent(to, err))
    {
        return false;
    }

    if (!existsAny(to) && renameOver(from, to, nullptr))
    {
        return true; // a rename never replaces what is there; that goes through the copy below
    }

    // Different volumes (backup dir vs. install dir): copy, then remove the source.
    if (!copyTree(from, to, err))
    {
        return false;
    }

    return removeTree(from, err);
}

bool Files::installFile(const std::string& src, const std::string& dest, const std::string& expectedSha256, int mode,
                        std::string* err, const std::function<void(std::int64_t)>& onChunk)
{
    if (isDir(src))
    {
        return fail(err, "cannot read " + src + ": file to open is a directory");
    }

    const auto in = Disk::here().source(src);

    if (!in->why().empty())
    {
        return fail(err, "cannot read " + src + ": " + in->why());
    }

    if (!ensureParent(dest, err))
    {
        return false;
    }

    const auto out = AtomicFile::open(dest);

    if (out->replacesReadOnly())
    {
        return fail(err, "cannot write " + dest + ": Existing file " + out->finalPath() + " is not writable");
    }

    if (!out->isOpen())
    {
        return fail(err, "cannot write " + dest + ": " + out->why());
    }

    base::Sha256 hash;
    std::string buf(std::size_t(1) << 20, '\0');
    std::ptrdiff_t n = 0;

    while ((n = in->read(buf.data(), buf.size())) > 0)
    {
        const std::string_view chunk(buf.data(), std::size_t(n));

        hash.add(chunk);

        if (!out->write(chunk))
        {
            return fail(err, "write failed for " + dest + ": " + out->why());
        }

        if (onChunk)
        {
            onChunk(n);
        }
    }

    if (n < 0)
    {
        return fail(err, "read failed for " + src);
    }

    if (!expectedSha256.empty() && base::Crypto::toHex(hash.finish()) != expectedSha256)
    {
        return fail(err, "payload file " + src + " does not match its recorded checksum");
    }

    out->setMode(mode >= 0 ? mode : (std::max(modeOf(src), 0) | 0200));

    if (!out->commit())
    {
        return fail(err, "cannot finalize " + dest + ": " + out->why());
    }

    return true;
}

bool Files::onlyParkedFiles(const std::string& dir)
{
    return Disk::here().onlyParkedFiles(dir);
}

bool Files::deleteAtReboot(const std::string& path)
{
    return Disk::here().deleteAtReboot(path);
}

std::string Files::readLink(const std::string& path)
{
    return Disk::here().readLink(path);
}

bool Files::makeSymlink(const std::string& target, const std::string& linkPath, std::string* err)
{
    return Disk::here().makeSymlink(target, linkPath, err);
}

bool Files::writeFile(const std::string& path, std::string_view data, int keepMode, std::string* err)
{
    if (!ensureParent(path, err))
    {
        return false;
    }

    const auto file = AtomicFile::open(path);

    if (file->replacesReadOnly())
    {
        return fail(err, "cannot write " + path + ": Existing file " + file->finalPath() + " is not writable");
    }

    if (!file->isOpen())
    {
        return fail(err, "cannot write " + path + ": " + file->why());
    }

    if (keepMode >= 0)
    {
        file->setMode(keepMode);
    }

    if (!file->write(data) || !file->commit())
    {
        return fail(err, "cannot write " + path + ": " + file->why());
    }

    return true;
}

bool Files::replaceFile(const std::string& path, std::string_view data, const Rights& rights, std::string* err)
{
    if (isLink(path))
    {
        return fail(err, path + " is a link");
    }

    const auto file = AtomicFile::open(path, AtomicFile::Link::WriteThrough, true);

    if (file->replacesReadOnly())
    {
        return fail(err, "cannot write " + path + ": it is read-only");
    }

    if (!file->isOpen())
    {
        return fail(err, "cannot write " + path + ": " + file->why());
    }

    file->setRights(rights);

    if (!file->write(data) || !file->commit())
    {
        return fail(err, "cannot write " + path + ": " + file->why());
    }

    return true;
}

bool Files::rightsOf(const std::string& path, Rights* out, std::string* err)
{
    return Disk::here().rightsOf(path, out, err);
}

bool Files::guarded()
{
    return Place::guarded();
}

void Files::guardForTests(bool on)
{
    Place::guardForTests(on);
}

bool Files::makeRootOwnedDir(const std::string& dir, std::string* err)
{
    if (!Place::guarded())
    {
        return makePath(dir) || fail(err, "cannot create " + dir);
    }

    std::string why;
    if (existsAny(dir) && !base::TrustedPath::isTrusted(dir, &why) && !removeTree(dir, err))
    {
        return false;
    }

    if (!makePath(dir))
    {
        return fail(err, "cannot create " + dir);
    }

    return Disk::here().shareFolder(dir, err);
}

bool Files::readRootOwned(const std::string& path, std::int64_t maxBytes, std::string* out, std::string* err)
{
    return read(path, maxBytes, true, out, err);
}

bool Files::readFileLimited(const std::string& path, std::int64_t maxBytes, std::string* out, std::string* err)
{
    return read(path, maxBytes, false, out, err);
}

bool Files::read(const std::string& path, std::int64_t maxBytes, bool rootOwned, std::string* out, std::string* err)
{
    if (isDir(path))
    {
        return fail(err, "cannot read " + path + ": file to open is a directory");
    }

    const auto in = Disk::here().source(path);

    if (!in->why().empty())
    {
        return fail(err, "cannot read " + path + ": " + in->why());
    }

    if (const std::string doubt = rootOwned ? in->doubtAbout(path) : std::string(); !doubt.empty())
    {
        return fail(err, doubt);
    }

    std::error_code ec;
    const auto size = fs::file_size(Fs::path(path), ec);

    const auto tooBig = [&]
    {
        return fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes");
    };

    if (!ec && std::int64_t(size) > maxBytes)
    {
        return tooBig();
    }

    // read to the end, not to the stat size: /proc and pipes report 0
    out->clear();

    std::string buf(64 * 1024, '\0');
    std::ptrdiff_t n = 0;

    while ((n = in->read(buf.data(), buf.size())) > 0)
    {
        out->append(buf.data(), std::size_t(n));

        if (std::int64_t(out->size()) > maxBytes)
        {
            return tooBig();
        }
    }

    if (n < 0)
    {
        return fail(err, "cannot read " + path);
    }

    return true;
}

} // namespace updraft::uds
