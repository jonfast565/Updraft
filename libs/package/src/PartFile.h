// +--------------------------------------------------------------------------------------------------+
// | File:        PartFile.h                                                                          |
// | Description: Writes the rebuilt target into `part`, hashing as it goes; removed again on any     |
// |              failure.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <zstd.h>

namespace updraft::pkg
{

namespace fs = std::filesystem;

// Writes the rebuilt target into `part`, hashing as it goes; removed again on any failure.
class PartFile
{
public:
    explicit PartFile(std::string path)
        : m_path(std::move(path))
    {}

    ~PartFile()
    {
        if (!m_kept)
        {
            discard();
        }
    }

    bool open()
    {
        std::error_code ec;

        fs::remove(m_path, ec); // never write through something that was left (or planted) under this name
        m_f.reset(std::fopen(m_path.c_str(), "wbx"));
        return bool(m_f);
    }

    bool write(std::string_view d)
    {
        m_hash.add(d);
        return std::fwrite(d.data(), 1, d.size(), m_f.get()) == d.size();
    }

    bool close() { return std::fclose(m_f.release()) == 0; }

    std::string digestHex() { return base::Crypto::toHex(m_hash.finish()); }

    bool moveTo(const std::string& dest)
    {
        std::error_code ec;

        fs::rename(m_path, dest, ec); // replaces an existing target
        m_kept = !ec;
        return m_kept;
    }

    const std::string& path() const { return m_path; }

private:
    struct Closer
    {
        void operator()(std::FILE* f) const { std::fclose(f); }
    };

    void discard()
    {
        m_f.reset();

        std::error_code ec;

        fs::remove(m_path, ec);
    }

    std::string m_path;
    std::unique_ptr<std::FILE, Closer> m_f;
    base::Sha256 m_hash;
    bool m_kept = false;
};

} // namespace updraft::pkg
