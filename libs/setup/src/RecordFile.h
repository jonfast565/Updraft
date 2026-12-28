// +--------------------------------------------------------------------------------------------------+
// | File:        RecordFile.h                                                                        |
// | Description: The installation record's files and the private copy of the package.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Sha256.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/InstallLogEntry.h"

#include <cstdio>
#include <filesystem>
#include <optional>

namespace updraft::setup
{

using namespace uds;
namespace fs = std::filesystem;

// The installation record's files and the private copy of the package.
class RecordFile
{
    static constexpr std::size_t kMaxRecordFile = 256u << 20;

public:
    static std::string join(const std::string& dir, const std::string& name)
    {
        return dir.empty() ? name : dir + "/" + name;
    }

    static bool exists(const std::string& path)
    {
        std::error_code ec;

        return fs::exists(base::Fs::path(path), ec);
    }

    static bool isFile(const std::string& path)
    {
        std::error_code ec;

        return fs::is_regular_file(base::Fs::path(path), ec);
    }

    static void remove(const std::string& path)
    {
        std::error_code ec;

        fs::remove(base::Fs::path(path), ec);
    }

    // The canonical path, or "" when there is nothing there.
    static std::string canonical(const std::string& path)
    {
        std::error_code ec;
        const fs::path text = fs::canonical(base::Fs::path(path), ec);

        return ec ? std::string() : base::Fs::utf8(text);
    }

    // A file that must not exist yet ("x": O_EXCL, so a link planted under the name is not followed).
    static std::FILE* createNew(const std::string& path)
    {
#ifdef _WIN32
        return _wfopen(base::Fs::path(path).c_str(), L"wbx");
#else
        return std::fopen(path.c_str(), "wbx");
#endif
    }

    // Readers see the old or the new content. What an administrator's setup writes is read again as root: see
    // Files::readRootOwned.
    static bool writeAtomic(const std::string& path, std::string_view data)
    {
        return Files::writeFile(path, data, Files::guarded() ? 0644 : -1, nullptr);
    }

    static std::optional<std::string> read(const std::string& path, std::string* err)
    {
        std::string text;

        return Files::readRootOwned(path, kMaxRecordFile, &text, err) ? std::optional(text) : std::nullopt;
    }

    // Copies and/or hashes in 1 MiB chunks so a large package shows progress: `report` gets 0..1.
    static bool stream(const std::string& from, const std::string& to, base::Sha256* hash,
                       const std::function<void(double)>& report);

    static std::string digest(std::string_view text)
    {
        base::Sha256 hash;

        hash.add(text);
        return base::Crypto::toHex(hash.finish());
    }

    static base::Json readJson(const std::string& path)
    {
        const auto text = read(path, nullptr);
        const auto doc = text ? base::Json::parse(*text) : std::nullopt;

        return doc ? *doc : base::Json();
    }

    static InstallLog logFromText(const std::string& text)
    {
        const auto doc = base::Json::parse(text);

        return InstallLogEntry::fromJsonArray(doc && doc->isArray() ? *doc : base::Json(base::Json::Array{}));
    }
};

} // namespace updraft::setup
