#pragma once
// Helpers the suites share: waiting for an async API, reading and writing whole files, and a snapshot of a folder
// tree to assert "nothing changed". The Qt suites include tests/gui/support/QtTestUtil.h for the Qt versions.
#include "Files.h"
#include "Test.h"
#include "updraft/base/Crypto.h"

#include <cstdio>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::test
{

// Runs an async API taking a completion callback and waits (running the suite's event loop) until it fires.
template <typename T>
std::optional<T> await(const std::function<void(std::function<void(T)>)>& start, int timeoutMs = 15000)
{
    std::optional<T> out;
    start(
        [&out](T r)
        {
            out.emplace(std::move(r));
        });
    (void)::updraft::test::Wait::waitFor(
        [&]
        {
            return out.has_value();
        },
        timeoutMs);
    return out;
}

inline std::string readAll(const std::string& path)
{
    File f(path);
    return f.open(File::ReadOnly) ? f.readAll() : std::string();
}

// Creates parent folders; `perm` (Qt's permission bits, when non-zero) is applied after writing.
inline bool writeFile(const std::string& path, std::string_view data, File::Permissions perm = 0)
{
    Dir().mkpath(FileInfo(path).absolutePath());
    File f(path);

    if (!f.open(File::WriteOnly))
    {
        return false;
    }

    f.write(data);
    f.close();

    if (perm)
    {
        f.setPermissions(perm);
    }

    return true;
}

// path -> "type size sha mode"; symlinks record their target. Used to assert "filesystem identical" after rollback.
inline std::map<std::string, std::string> snapshot(const std::string& root)
{
    std::map<std::string, std::string> s;
    auto hex = [](int v)
    {
        char b[16];
        std::snprintf(b, sizeof b, "%x", unsigned(v));
        return std::string(b);
    };

    DirIterator it(root, DirIterator::Subdirectories);
    while (it.hasNext())
    {
        it.next();
        const FileInfo fi = it.fileInfo();
        const std::string rel = fi.filePath().substr(root.size());

        if (fi.isSymLink())
        {
            s[rel] = "link " + fi.symLinkTarget();
            continue;
        }

        if (fi.isDir())
        {
            s[rel] = "dir " + hex(fi.permissions());
            continue;
        }

        File f(fi.filePath());

        if (!f.open(File::ReadOnly))
        {
            continue;
        }

        s[rel] = "file " + std::to_string(fi.size()) + " " + base::Crypto::sha256Hex(f.readAll()) + " " +
                 hex(fi.permissions());
    }

    return s;
}

// A file that holds `token`, for --token-file: a token is never an argument.
inline const std::string& tokenFile(const std::string& token)
{
    static const TempDir dir;
    static std::map<std::string, std::string> files;
    std::string& path = files[token];

    if (path.empty())
    {
        path = dir.path() + "/token-" + std::to_string(files.size());
    }

    writeFile(path, token + "\n");
    return path;
}

} // namespace updraft::test
