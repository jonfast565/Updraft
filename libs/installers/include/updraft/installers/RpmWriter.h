// +--------------------------------------------------------------------------------------------------+
// | File:        RpmWriter.h                                                                         |
// | Description: Writes an RPM package without rpm.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Export.h"
#include "updraft/installers/Job.h"
#include "updraft/installers/LinuxContents.h"

#include <cstdint>
#include <string>

namespace updraft::installers
{

class PackedStream;
class RpmHeader;
struct RpmFiles;

// Writes an RPM package without rpm.
class UPDRAFT_INSTALLERS_EXPORT RpmWriter
{
public:
    static constexpr std::int64_t kMost = std::int64_t(2) << 30; // its sizes are 32-bit numbers

    // "" or why not; what was written until then stays.
    static std::string write(const LinuxContents& contents, const std::string& file, const Job& job = {});

private:
    // The files as an archive in `out`, and the list of them.
    static std::string pack(const LinuxContents& contents, PackedStream* out, RpmFiles* list, const Job& job);
    static std::string addBytes(const PackedFile& file, PackedStream* out, std::string* digest,
                                const std::function<bool(std::int64_t)>& went);

    static std::string header(const LinuxContents& contents, const RpmFiles& files, const std::string& payloadDigest);
    static void addAbout(RpmHeader* header, const LinuxContents& contents, std::uint32_t size);
    static void addScripts(RpmHeader* header, const LinuxContents& contents);
    static void addFiles(RpmHeader* header, const RpmFiles& files);
    static void addPayload(RpmHeader* header, const std::string& digest);
    static void addRelations(RpmHeader* header, const LinuxContents& contents);

    struct Payload
    {
        std::string file;
        std::int64_t size = 0;
        std::int64_t plainSize = 0;
    };

    static std::string signature(const std::string& header, const Payload& payload, std::string* why);
    static std::string lead(const LinuxContents& contents);
};

} // namespace updraft::installers
