// +--------------------------------------------------------------------------------------------------+
// | File:        DiskImage.h                                                                         |
// | Description: Turns a listed disk image into a new VM's disk with qemu-img, refusing images that  |
// |              refer to other files.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A disk image the owner of a VM host listed, as the start of a new VM's disk. qemu-img does the work. The file is not
// trusted: its format is the owner's word and never guessed from its content, and an image that refers to any other
// file is refused, since that could be any file of this computer.

#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmHost.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT DiskImage
{
public:
    struct Size
    {
        std::int64_t disk = 0; // as a guest sees it
        std::int64_t file = 0; // what the image takes here
    };

    struct Problem
    {
        // code: "" = none | image-file | image-size | disk-space
        std::string code;
        std::string detail;
    };

    DiskImage(std::string qemuImg, VmHost::Exec exec)
        : m_qemuImg(std::move(qemuImg)),
          m_exec(std::move(exec))
    {}

    static bool knownFormat(std::string_view format); // qcow2 | raw | vmdk | vhdx
    static std::string
    formatOf(const std::string& file); // by its extension; "" when that does not say (.img is anything)
    static std::string defaultTool();  // where qemu-img usually is on this system

    // `target` becomes a disk of `gib` GiB in `targetFormat` that starts with what the image holds. A part of one is
    // taken away.
    Problem write(const std::string& file, const std::string& format, const std::string& target,
                  const std::string& targetFormat, int gib) const;
    // What `qemu-img info --output=json` said about it: "" and its size, or why it is refused.
    static std::string read(const std::string& json, const std::string& file, const std::string& format, Size* out);

private:
    static bool refersElsewhere(const base::Json& info, const std::string& file, int depth);
    std::string failed(const std::string& what, const base::Process::Outcome& o, const std::string& file,
                       const std::string& target) const;
    std::string m_qemuImg;
    VmHost::Exec m_exec;
};

} // namespace updraft::vm_hosts
