// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsDisk.h                                                                       |
// | Description: The disks of Windows.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Disk.h"

#include <string>
#include <vector>

namespace updraft::files
{

// The disks of Windows. The way to a file is looked at before it is used, by path: no junction and no link in a folder
// that others can change. What is opened is looked at once more when it is open.
class WindowsDisk : public Disk
{
public:
    std::vector<Entry> roots() const override;
    std::string list(const std::string& folder, std::vector<Entry>* out, const Sieve& sieve) const override;
    std::string look(const std::string& path, Entry* out) const override;
    std::string inspect(const std::string& path, Entry* out, Facts* facts) const override;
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

    bool sameLetters() const override { return true; }

    std::string fitting(const std::string& name) const override;
    void markForeign(const std::string& path) override;

private:
    static std::string code(unsigned long error);
    static std::string ownerOf(const std::string& path);
    static std::string barred(const std::string& path); // "" when the way there is good
    static std::wstring wide(const std::string& path);
    static std::string variable(const wchar_t* name, const char* otherwise);
};

} // namespace updraft::files
