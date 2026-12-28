// +--------------------------------------------------------------------------------------------------+
// | File:        TestUtil.h                                                                          |
// | Description: Waiting for an async call, reading and writing whole files, and snapshots of folder |
// |              trees.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Helpers the suites share: waiting for an async API, reading and writing whole files, and a snapshot of a folder
// tree to assert "nothing changed". The Qt suites include tests/gui/support/QtTestUtil.h for the Qt versions.
#include "Dir.h"
#include "DirIterator.h"
#include "File.h"
#include "FileInfo.h"
#include "TempDir.h"
#include "updraft/base/Crypto.h"
#include "Wait.h"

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

    const auto err = [&out](T r)
    {
        out.emplace(std::move(r));
    };

    start(err);

    const auto done = [&]
    {
        return out.has_value();
    };

    (void)::updraft::test::Wait::waitFor(done, timeoutMs);
    return out;
}

inline std::string readAll(const std::string& path)
{
    File file(path);

    return file.open(File::ReadOnly) ? file.readAll() : std::string();
}

// Creates parent folders; `perm` (Qt's permission bits, when non-zero) is applied after writing.
inline bool writeFile(const std::string& path, std::string_view data, File::Permissions perm = 0)
{
    Dir().mkpath(FileInfo(path).absolutePath());

    File file(path);

    if (!file.open(File::WriteOnly))
    {
        return false;
    }

    file.write(data);
    file.close();

    if (perm)
    {
        file.setPermissions(perm);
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

        File file(fi.filePath());

        if (!file.open(File::ReadOnly))
        {
            continue;
        }

        s[rel] = "file " + std::to_string(fi.size()) + " " + base::Crypto::sha256Hex(file.readAll()) + " " +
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
