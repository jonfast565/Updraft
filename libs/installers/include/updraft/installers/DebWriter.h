// +--------------------------------------------------------------------------------------------------+
// | File:        DebWriter.h                                                                         |
// | Description: Writes a Debian package without dpkg.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Export.h"
#include "updraft/installers/Job.h"
#include "updraft/installers/LinuxContents.h"

#include <iosfwd>
#include <string>
#include <vector>

namespace updraft::installers
{

// Writes a Debian package without dpkg.
class UPDRAFT_INSTALLERS_EXPORT DebWriter
{
public:
    // "" or why not; what was written until then stays.
    static std::string write(const LinuxContents& contents, const std::string& file, const Job& job = {});

private:
    // A tar archive of `files` in `out`; `sums` gets their check sums as md5sum prints them.
    static std::string pack(const std::vector<PackedFile>& files, const std::string& out, bool compressed,
                            std::string* sums, const Job& job);
    static std::vector<PackedFile> withParents(std::vector<PackedFile> files); // dpkg wants every folder on the way
    static std::vector<PackedFile> controlFiles(const LinuxContents& contents, const std::string& sums);
    static std::string field(const std::string& value, std::size_t width);
    static std::string memberHead(const std::string& name, std::int64_t size);
    static std::string addMember(const std::string& name, const std::string& from, std::ofstream* out);
};

} // namespace updraft::installers
