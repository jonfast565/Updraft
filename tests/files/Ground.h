// +--------------------------------------------------------------------------------------------------+
// | File:        Ground.h                                                                            |
// | Description: A folder on this computer's disk with files in it, and what it takes to work on     |
// |              them.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "updraft/base/Fs.h"
#include "updraft/files/FileBook.h"
#include "updraft/files/Reach.h"
#include "updraft/files/Task.h"

#include <memory>
#include <string>
#include <vector>

// A folder on this computer's disk with files in it, and what it takes to work on them.
class Ground
{
public:
    Ground()
        : disk(updraft::files::Disk::here())
    {
        std::error_code ec;

        root = updraft::base::Fs::utf8(std::filesystem::canonical(updraft::base::Fs::path(dir.path()), ec));
        limit({});
    }

    void limit(std::vector<std::string> folders, std::vector<std::string> never = {})
    {
        reach = std::make_unique<updraft::files::Reach>(*disk, std::move(folders), std::move(never));
    }

    std::string at(const std::string& name) const { return root + "/" + name; }

    void file(const std::string& name, const std::string& text) const
    {
        updraft::base::Fs::makeDirs(at(name).substr(0, at(name).rfind('/')));
        updraft::base::Fs::writeFileAtomic(at(name), text);
    }

    void folder(const std::string& name) const { updraft::base::Fs::makeDirs(at(name)); }

    std::string text(const std::string& name) const
    {
        return updraft::base::Fs::readFile(at(name), 1 << 30).value_or("(none)");
    }

    bool has(const std::string& name) const
    {
        std::error_code ec;

        return std::filesystem::exists(std::filesystem::symlink_status(updraft::base::Fs::path(at(name)), ec));
    }

    int count(const std::string& name) const
    {
        std::vector<updraft::files::Entry> entries;

        disk->list(at(name), &entries);
        return int(entries.size());
    }

    updraft::files::Task::Around around(updraft::files::Courier* courier = nullptr, std::uint64_t most = 0)
    {
        const auto l1 = [](const auto*) {};

        return { *disk, *reach, std::shared_ptr<updraft::files::Courier>(courier, l1), most };
    }

    // Does it to its end, and says how that was.
    std::string run(updraft::files::Operation op, bool again = false)
    {
        op.number = ++number;
        last = updraft::files::Task::make(around(), std::move(op), again);

        while (last->run() != updraft::files::Task::Turn::Done)
        {
        }

        return last->code();
    }

    updraft::files::Operation op(updraft::files::Operation::Kind kind, std::vector<std::string> names,
                                 const std::string& to = {}, bool replace = false) const
    {
        updraft::files::Operation out;
        out.kind = kind;
        out.to = to;
        out.replace = replace;

        for (const std::string& name : names)
        {
            out.paths.push_back(kind == updraft::files::Operation::Kind::Send ? name : at(name));
        }

        return out;
    }

    updraft::test::TempDir dir;
    std::string root;
    std::unique_ptr<updraft::files::Disk> disk;
    std::unique_ptr<updraft::files::Reach> reach;
    std::unique_ptr<updraft::files::Task> last;
    std::uint64_t number = 0;
};
