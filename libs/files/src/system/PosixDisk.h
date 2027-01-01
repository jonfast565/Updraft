#pragma once
#include "updraft/base/Place.h"
#include "updraft/files/Disk.h"

#include <string>
#include <vector>

struct stat;

namespace updraft::files
{

// The disks of a Mac, of Linux and of Haiku. Every way to a file goes through open folders from "/" on, so that
// nobody can put a link in between, and a link counts only where root made it in a folder nobody else can change.
class PosixDisk : public Disk
{
public:
    std::vector<Entry> roots() const override;
    std::string list(const std::string& folder, std::vector<Entry>* out) const override;
    std::string look(const std::string& path, Entry* out) const override;
    std::vector<Entry::Id> way(const std::string& path) const override;
    std::unique_ptr<Source> open(const std::string& path, std::string* why) const override;
    std::unique_ptr<Sink> fill(const std::string& path, bool goOn, std::string* why) override;
    std::string settle(const std::string& filled, const std::string& path, bool replace, std::int64_t changed,
                       const std::string& like) override;
    std::string makeFolder(const std::string& path) override;
    std::string rename(const std::string& from, const std::string& to) override;
    std::string remove(const std::string& path) override;
    std::int64_t freeBytes(const std::string& path) const override;
    std::vector<std::string> fixed() const override;
    bool sameLetters() const override;

private:
    using At = base::Place;

    static std::string code(int error);
    static std::string placed(const At& at); // "" when the way there is good
    static Entry entry(int folder, const std::string& name, const struct stat& st);
    static std::string take(const At& from, const At& to, bool replace);
    static std::vector<std::string> volumes();
};

} // namespace updraft::files
