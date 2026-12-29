// +--------------------------------------------------------------------------------------------------+
// | File:        BenchDisk.h                                                                         |
// | Description: A folder of this computer as the disk an installer works on.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/plain_setup/SetupDisk.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <system_error>

namespace plain = updraft::plain_setup;
namespace fs = std::filesystem;

// A folder of this computer as the disk an installer works on. It can fail at any of its changes, and files can be in
// use as on Windows: they can be moved, but not removed.
class BenchDisk : public plain::SetupDisk
{
public:
    int failAt = -1;          // counts down with each change
    bool staysBroken = false; // the power went: nothing works after it
    int changes = 0;
    std::set<std::string> locked; // names that can't even be moved
    bool oldInUse = false;        // what was moved away can't be removed
    std::vector<std::string> later;
    std::int64_t free = -1;

    std::string join(const std::string& folder, const std::string& path) const override { return folder + "/" + path; }

    Kind kind(const std::string& path) const override
    {
        std::error_code ec;
        const auto what = fs::symlink_status(at(path), ec).type();

        return what == fs::file_type::regular     ? Kind::File
               : what == fs::file_type::directory ? Kind::Folder
               : what == fs::file_type::not_found ? Kind::Nothing
                                                  : Kind::Other;
    }

    bool makeFolder(const std::string& path) override
    {
        std::error_code ec;

        return works() && fs::create_directory(at(path), ec);
    }

    bool removeFolder(const std::string& path) override
    {
        std::error_code ec;

        return works() && kind(path) == Kind::Folder && fs::remove(at(path), ec);
    }

    bool removeFile(const std::string& path) override
    {
        std::error_code ec;
        const bool isInUse = oldInUse && path.find("/~setup/gone") != std::string::npos;

        return works() && !isInUse && kind(path) == Kind::File && fs::remove(at(path), ec);
    }

    void removeLater(const std::string& path) override { later.push_back(path); }

    bool move(const std::string& from, const std::string& to) override
    {
        std::error_code ec;

        if (!works() || kind(to) != Kind::Nothing || locked.contains(fs::path(from).filename().string()))
        {
            return false;
        }

        fs::rename(at(from), at(to), ec);
        return !ec;
    }

    std::vector<std::string> names(const std::string& folder) const override
    {
        std::vector<std::string> out;

        for (const auto& entry : fs::directory_iterator(at(folder)))
        {
            out.push_back(updraft::base::Fs::utf8(entry.path().filename()));
        }

        return out;
    }

    std::int64_t freeBytes(const std::string&) const override { return free; }

    std::unique_ptr<Output> create(const std::string& path) override
    {
        return works() ? std::make_unique<File>(*this, path) : nullptr;
    }

    std::optional<std::string> read(const std::string& path, std::size_t longest) const override
    {
        return updraft::base::Fs::readFile(path, longest);
    }

private:
    class File : public Output
    {
    public:
        File(BenchDisk& disk, const std::string& path)
            : m_disk(disk),
              m_out(at(path), std::ios::binary | std::ios::trunc)
        {}

        bool write(std::string_view bytes) override
        {
            m_out.write(bytes.data(), std::streamsize(bytes.size()));
            return m_disk.works() && m_out;
        }

        bool close() override
        {
            m_out.close();
            return m_disk.works() && m_out;
        }

    private:
        BenchDisk& m_disk;
        std::ofstream m_out;
    };

    static fs::path at(const std::string& path) { return updraft::base::Fs::path(path); }

    bool works()
    {
        ++changes;

        if (failAt == 0)
        {
            failAt = staysBroken ? 0 : -1;
            return false;
        }

        failAt -= failAt > 0 ? 1 : 0;
        return true;
    }
};
