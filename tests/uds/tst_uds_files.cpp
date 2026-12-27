#include "updraft/uds/Files.h"

#include "Test.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "ContainerOps.h"
#include "Files.h"
#include "TextOps.h"
#include "Utility.h"
#include "updraft/base/Text.h"
#include <cstdint>
#include <string>
#include <vector>

// The Qt helpers uds::Files replaced, kept to run the same steps on twin trees.
namespace reference
{

using namespace updraft;

int toMode(::updraft::test::File::Permissions p)
{
    return ::updraft::test::Perm::modeFromPermissions(p);
}

int modeOf(const std::string& path)
{
    const ::updraft::test::FileInfo fi(path);
    return fi.exists() ? toMode(fi.permissions()) : -1;
}

bool isInside(const std::string& child, const std::string& root)
{
    const std::string c = ::updraft::test::FileInfo(child).canonicalFilePath();
    const std::string r = ::updraft::test::FileInfo(root).canonicalFilePath();
    return !c.empty() && !r.empty() && c.starts_with(r + '/');
}

bool existsAny(const std::string& path)
{
    return ::updraft::test::FileInfo(path).isSymLink() || ::updraft::test::FileInfo::exists(path);
}

std::vector<std::string> missingDirs(const std::string& dir)
{
    std::vector<std::string> chain;

    std::string cur = ::updraft::test::Dir::cleanPath(dir);
    while (!cur.empty() && !::updraft::test::FileInfo::exists(cur))
    {
        chain.insert(chain.begin(), cur);
        const std::string parent = ::updraft::test::FileInfo(cur).path();

        if (parent == cur)
        {
            break;
        }

        cur = parent;
    }

    return chain;
}

bool ensureParent(const std::string& path, std::string* err)
{
    const std::string parent = ::updraft::test::FileInfo(path).absolutePath();

    if (::updraft::test::FileInfo(parent).isDir())
    {
        return true;
    }

    if (::updraft::test::Dir().mkpath(parent))
    {
        return true;
    }

    if (err)
    {
        *err = ::updraft::base::Text::qtArg(std::string("cannot create directory %1"), parent);
    }

    return false;
}

bool copyFile(const std::string& from, const std::string& to, std::string* err)
{
    if (!ensureParent(to, err))
    {
        return false;
    }

    if (::updraft::test::FileInfo(to).isSymLink() || ::updraft::test::FileInfo::exists(to))
    {
        ::updraft::test::File::remove(to);
    }

    ::updraft::test::File src(from);
    if (!src.copy(to))
    {
        if (err)
        {
            *err = ::updraft::test::TextOps::args(std::string("cannot copy %1 to %2: %3"),
                                                  { from, to, src.errorString() });
        }

        return false;
    }

    ::updraft::test::File::setPermissions(to, ::updraft::test::FileInfo(from).permissions());
    return true;
}

bool copyTree(const std::string& from, const std::string& to, std::string* err)
{
    const ::updraft::test::FileInfo fi(from);

    if (fi.isSymLink() || fi.isFile())
    {
        return copyFile(from, to, err);
    }

    if (!::updraft::test::Dir().mkpath(to))
    {
        if (err)
        {
            *err = ::updraft::base::Text::qtArg(std::string("cannot create %1"), to);
        }

        return false;
    }

    ::updraft::test::DirIterator it(from, ::updraft::test::Dir::AllEntries | ::updraft::test::Dir::NoDotAndDotDot |
                                              ::updraft::test::Dir::Hidden | ::updraft::test::Dir::System);
    while (it.hasNext())
    {
        it.next();

        if (!copyTree(it.filePath(), to + '/' + it.fileName(), err))
        {
            return false;
        }
    }

    ::updraft::test::File::setPermissions(to, fi.permissions());
    return true;
}

std::string readLink(const std::string& path)
{
#ifndef _WIN32
    std::string buf(4096, '\0');
    const ssize_t n = ::readlink(::updraft::test::File::encodeName(path).c_str(), buf.data(), size_t(buf.size()));
    return n > 0 ? ::updraft::test::File::decodeName(buf.substr(0, int(n))) : std::string();
#else
    return ::updraft::test::FileInfo(path).symLinkTarget();
#endif
}

bool readFileLimited(const std::string& path, std::int64_t maxBytes, std::string* out, std::string* err)
{
    ::updraft::test::File f(path);

    if (!f.open(::updraft::test::File::ReadOnly))
    {
        if (err)
        {
            *err = ::updraft::test::TextOps::args(std::string("cannot read %1: %2"), { path, f.errorString() });
        }

        return false;
    }

    if (f.size() > maxBytes)
    {
        if (err)
        {
            *err = ::updraft::base::Text::qtArg(
                ::updraft::base::Text::qtArg(std::string("%1 is larger than %2 bytes"), path),
                std::to_string(maxBytes));
        }

        return false;
    }

    *out = f.readAll();
    return true;
}

} // namespace reference

using updraft::uds::Files;

namespace
{

// Two identical trees, one per implementation, and a snapshot to compare them.
class Twins
{
public:
    Twins()
    {
        for (::updraft::test::TempDir* d : { &m_a, &m_b })
        {
            build(d->path());
        }
    }

    std::string a(const std::string& rel) const { return m_a.path() + '/' + rel; }

    std::string b(const std::string& rel) const { return (m_b.path() + '/' + rel); }

private:
    static void put(const std::string& p, const std::string& data, int mode)
    {
        ::updraft::test::Dir().mkpath(::updraft::test::FileInfo(p).path());
        ::updraft::test::File f(p);

        if (!f.open(::updraft::test::File::WriteOnly))
        {
            ::updraft::test::Log::fatal("cannot build the test tree");
        }

        f.write(data);
        f.close();
        ::chmod(::updraft::test::File::encodeName(p).c_str(), mode_t(mode));
    }

    static void build(const std::string& r)
    {
        put(r + "/f.txt", "hello\n", 0644);
        put(r + "/x.sh", "#!/bin/sh\n", 0755);
        put(r + "/ro.txt", "ro", 0444);
        put(r + "/d/one", "1", 0600);
        put(r + "/d/sub/two", "22", 0640);
        put(r + "/d/.hidden", "h", 0644);
        put(r + "/dest/old", "old", 0644);
        put(r + "/existing.txt", "previous", 0600);
        ::updraft::test::File::link("f.txt", r + "/link-file");
        ::updraft::test::File::link("d", r + "/link-dir");
        ::updraft::test::File::link("nowhere", r + "/dangling");
        ::updraft::test::File::link("d/one", r + "/d/link-in");
    }

    ::updraft::test::TempDir m_a, m_b;
};

} // namespace

class TstUdsFiles
{
public:
    void queriesMatch()
    {
        Twins t;
        for (const std::string& p :
        {
            "f.txt", "x.sh", "d", "link-file", "link-dir", "dangling", "missing", "d/sub/two", "missing/a/b",
            "d/sub/x/y"
        })
        {
            UPDRAFT_COMPARE(Files::modeOf(t.b(p)), reference::modeOf(t.a(p)));
            UPDRAFT_COMPARE(Files::existsAny(t.b(p)), reference::existsAny(t.a(p)));
            UPDRAFT_COMPARE(Files::readLink(t.b(p)), reference::readLink(t.a(p)));
            std::vector<std::string> rel;

            for (const std::string& m : Files::missingDirs(t.b(p)))
            {
                ::updraft::test::ListOps::append(rel, { ::updraft::test::TextOps::mid(m, int(t.b("").size())) });
            }

            std::vector<std::string> want;

            for (const std::string& m : reference::missingDirs(t.a(p)))
            {
                ::updraft::test::ListOps::append(want, { ::updraft::test::TextOps::mid(m, t.a("").size()) });
            }

            UPDRAFT_COMPARE(rel, want);
            UPDRAFT_COMPARE(Files::isInside(t.b(p), t.b("d")), reference::isInside(t.a(p), t.a("d")));

            std::string qd;
            std::string sd, se;
            std::string qe;
            for (std::int64_t cap : { std::int64_t(1), std::int64_t(1000) })
            {
                const bool qr = reference::readFileLimited(t.a(p), cap, &qd, &qe);
                UPDRAFT_COMPARE(Files::readFileLimited(t.b(p), cap, &sd, &se), qr);

                if (qr)
                {
                    UPDRAFT_COMPARE(sd, qd);
                }
            }
        }
    }
};

UPDRAFT_CASE(TstUdsFiles, queriesMatch)
