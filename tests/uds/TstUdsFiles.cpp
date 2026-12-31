#include "support/AnswerFile.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include "Twins.h"
#include "support/Dir.h"
#include "support/DirIterator.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/ListOps.h"
#include "support/Perm.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdint>
#include <string>
#include <vector>

namespace reference
{

// The Qt helpers uds::Files replaced, kept to run the same steps on twin trees.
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
    const std::string canonicalFilePath = ::updraft::test::FileInfo(child).canonicalFilePath();
    const std::string text = ::updraft::test::FileInfo(root).canonicalFilePath();

    return !canonicalFilePath.empty() && !text.empty() && canonicalFilePath.starts_with(text + '/');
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

class TstUdsFiles
{
public:
    void queriesMatch()
    {
        Twins twins;
        for (const std::string& p :
        {
            "f.txt", "x.sh", "d", "link-file", "link-dir", "dangling", "missing", "d/sub/two", "missing/a/b",
            "d/sub/x/y"
        })
        {
            UPDRAFT_COMPARE(Files::modeOf(twins.b(p)), reference::modeOf(twins.a(p)));
            UPDRAFT_COMPARE(Files::existsAny(twins.b(p)), reference::existsAny(twins.a(p)));
            UPDRAFT_COMPARE(Files::readLink(twins.b(p)), reference::readLink(twins.a(p)));

            std::vector<std::string> rel;

            for (const std::string& m : Files::missingDirs(twins.b(p)))
            {
                ::updraft::test::ListOps::append(rel, { ::updraft::test::TextOps::mid(m, int(twins.b("").size())) });
            }

            std::vector<std::string> want;

            for (const std::string& m : reference::missingDirs(twins.a(p)))
            {
                ::updraft::test::ListOps::append(want, { ::updraft::test::TextOps::mid(m, twins.a("").size()) });
            }

            UPDRAFT_COMPARE(rel, want);
            UPDRAFT_COMPARE(Files::isInside(twins.b(p), twins.b("d")), reference::isInside(twins.a(p), twins.a("d")));

            std::string qd;
            std::string sd;
            std::string se;
            std::string qe;
            for (std::int64_t cap : { std::int64_t(1), std::int64_t(1000) })
            {
                const bool qr = reference::readFileLimited(twins.a(p), cap, &qd, &qe);

                UPDRAFT_COMPARE(Files::readFileLimited(twins.b(p), cap, &sd, &se), qr);

                if (qr)
                {
                    UPDRAFT_COMPARE(sd, qd);
                }
            }
        }
    }

    // Every file operation on every kind of path: whether it worked and what is on the disk afterwards, as
    // answers/file-operations.txt has it. A failed one must leave everything as it was.
    void everyOperationOnEveryKindOfPath()
    {
        static const char* const kOps[] =
        {
            "copyFile", "copyTree", "moveTree", "installFile", "installFileMode", "installFileBadSum", "makeSymlink",
            "rename"
        };

        static const char* const kAlone[] =
        {
            "removeTree", "removeFileOrLink", "removeEmptyDir", "writeFile", "writeFileKeep", "ensureParent"
        };

        static const char* const kPaths[] =
        {
            "f.txt", "x.sh", "ro.txt", "d", "link-file", "link-dir", "dangling", "missing", "dest", "existing.txt",
            "new/deep/file", "d/link-in"
        };

        const ::mode_t mask = ::umask(022);
        std::string text = "# operation, from, to: whether it worked, then what is gone (-) and new or changed (+)\n";

        for (const char* from : kPaths)
        {
            for (const char* op : kAlone)
            {
                text += tried(op, from, "");
            }

            for (const char* op : kOps)
            {
                for (const char* to :
                {
                    "dest", "out.txt", "existing.txt", "ro.txt", "new/deep/file", "link-file", "dangling", "f.txt/x"
                })
                {
                    text += tried(op, from, to);
                }
            }
        }

        ::umask(mask);
        updraft::test::AnswerFile::compare(UDS_ANSWERS "/file-operations.txt", text);
    }

private:
    static std::string tried(const std::string& op, const std::string& from, const std::string& to)
    {
        const Twins twins;
        const std::set<std::string> before = listing(twins.b(""));
        std::string err;
        const bool good = operate(op, twins.b(from), twins.b(to), &err);
        const std::set<std::string> after = listing(twins.b(""));
        std::string text = op + " " + from + (to.empty() ? "" : " " + to) + (good ? ": yes" : ": no");

        for (const std::string& line : before)
        {
            text += after.contains(line) ? "" : "\t-" + line;
        }

        for (const std::string& line : after)
        {
            text += before.contains(line) ? "" : "\t+" + line;
        }

        return text + "\n";
    }

    static bool operate(const std::string& op, const std::string& from, const std::string& to, std::string* err)
    {
        const std::string sum = updraft::base::Crypto::sha256Hex("hello\n");
        const std::map<std::string, std::function<bool()>> table =
        {
            {
                "copyFile",
                [&]
                {
                    return Files::copyFile(from, to, err);
                }
            },
            {
                "copyTree",
                [&]
                {
                    return Files::copyTree(from, to, err);
                }
            },
            {
                "moveTree",
                [&]
                {
                    return Files::moveTree(from, to, err);
                }
            },
            {
                "rename",
                [&]
                {
                    return Files::rename(from, to);
                }
            },
            {
                "installFile",
                [&]
                {
                    return Files::installFile(from, to, {}, -1, err);
                }
            },
            {
                "installFileMode",
                [&]
                {
                    return Files::installFile(from, to, sum, 0700, err);
                }
            },
            {
                "installFileBadSum",
                [&]
                {
                    return Files::installFile(from, to, "00", -1, err);
                }
            },
            {
                "makeSymlink",
                [&]
                {
                    return Files::makeSymlink("f.txt", to, err);
                }
            },
            {
                "removeTree",
                [&]
                {
                    return Files::removeTree(from, err);
                }
            },
            {
                "removeFileOrLink",
                [&]
                {
                    return Files::removeFileOrLink(from);
                }
            },
            {
                "removeEmptyDir",
                [&]
                {
                    return Files::removeEmptyDir(from);
                }
            },
            {
                "writeFile",
                [&]
                {
                    return Files::writeFile(from, "new\n", -1, err);
                }
            },
            {
                "writeFileKeep",
                [&]
                {
                    return Files::writeFile(from, "new\n", 0751, err);
                }
            },
            {
                "ensureParent",
                [&]
                {
                    return Files::ensureParent(from + "/x", err);
                }
            }
        };

        return table.at(op)();
    }

    static std::set<std::string> listing(const std::string& root)
    {
        std::set<std::string> lines;

        for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
        {
            const std::string path = entry.path().string();
            const std::string name = path.substr(root.size());

            if (entry.is_symlink())
            {
                lines.insert(name + " -> " + Files::readLink(path));
                continue;
            }

            char mode[16];
            std::string data;

            std::snprintf(mode, sizeof mode, "%o", unsigned(Files::modeOf(path)));

            if (entry.is_directory())
            {
                lines.insert(name + "/ " + mode);
                continue;
            }

            Files::readFileLimited(path, 1000, &data, nullptr);
            lines.insert(name + " " + mode + " " + updraft::base::Json(data).dump());
        }

        return lines;
    }
};

UPDRAFT_CASE(TstUdsFiles, queriesMatch)
UPDRAFT_CASE(TstUdsFiles, everyOperationOnEveryKindOfPath)
