#include "updraft/agent/DiskImage.h"

#include "updraft/agent/VmSnapshots.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Fs;
using base::Json;
using base::Text;

bool DiskImage::knownFormat(std::string_view f)
{
    return f == "qcow2" || f == "raw" || f == "vmdk" || f == "vhdx";
}

std::string DiskImage::formatOf(const std::string& file)
{
    const std::size_t dot = file.find_last_of("./\\");
    const std::string end =
        dot == std::string::npos || file[dot] != '.' ? std::string() : Text::lower(file.substr(dot + 1));
    return knownFormat(end) ? end : std::string();
}

std::string DiskImage::defaultTool()
{
#ifdef __APPLE__
    return Fs::existsAny("/opt/homebrew") ? "/opt/homebrew/bin/qemu-img" : "/usr/local/bin/qemu-img";
#else
    return "/usr/bin/qemu-img";
#endif
}

// Every file it is made of has to be the image itself: a backing file, a data file and a VMware extent all show up as another one.
bool DiskImage::refersElsewhere(const Json& info, const std::string& file, int depth)
{
    if (depth > 8)
    {
        return true;
    }

    if (info.isArray())
    {
        return std::any_of(info.array().begin(), info.array().end(),
                           [&](const Json& e)
                           {
                               return refersElsewhere(e, file, depth + 1);
                           });
    }

    for (const auto& [key, value] : info.object())
    {
        if (key == "backing-filename" || key == "full-backing-filename" || key == "data-file")
        {
            return true;
        }

        if (key == "filename" && value.asString() != file)
        {
            return true;
        }

        if (refersElsewhere(value, file, depth + 1))
        {
            return true;
        }
    }

    return false;
}

std::string DiskImage::read(const std::string& json, const std::string& file, const std::string& format, Size* out)
{
    const auto o = Json::parse(json);

    if (!o || !o->isObject() || (*o)["filename"].asString() != file)
    {
        return "qemu-img's answer could not be read";
    }

    if ((*o)["format"].asString() != format)
    {
        return "it is not a " + format + " image";
    }

    if (refersElsewhere(*o, file, 0))
    {
        return "it refers to another file, which is not allowed";
    }

    if ((*o)["encrypted"].asBool() || (*o)["format-specific"]["data"]["corrupt"].asBool())
    {
        return "it is encrypted or damaged";
    }

    constexpr std::int64_t most = std::int64_t(1) << 50;
    out->disk = (*o)["virtual-size"].integer().value_or(0);
    out->file = (*o)["actual-size"].integer().value_or(0);
    return out->disk > 0 && out->disk <= most && out->file >= 0 && out->file <= most
               ? ""
               : "it does not say how large it is";
}

// Its words go to the fleet server: without the owner's paths.
std::string DiskImage::failed(const std::string& what, const base::Process::Outcome& o, const std::string& file,
                              const std::string& target) const
{
    if (!o.started)
    {
        return "qemu-img could not be started; the owner sets where it is (vms.qemu_img)";
    }

    std::string said = Text::replaceAll(VmHost::failure("qemu-img " + what, o), file, "the image");

    if (!target.empty())
    {
        said = Text::replaceAll(said, target, "the new disk");
    }

    return Text::replaceAll(said, m_qemuImg, "qemu-img");
}

// Made at its full size first, then filled: qemu-img cannot make every format larger afterwards.
DiskImage::Problem DiskImage::write(const std::string& file, const std::string& format, const std::string& target,
                                    const std::string& targetFormat, int gib) const
{
    const auto info = m_exec(m_qemuImg, { "info", "-f", format, "--output=json", file });

    if (!info.ok())
    {
        return { "image-file", failed("info", info, file, {}) };
    }

    Size size;

    if (const std::string why = read(info.output, file, format, &size); !why.empty())
    {
        return { "image-file", why };
    }

    const std::int64_t asked = std::int64_t(gib) * 1024 * 1024 * 1024;
    if (size.disk > asked)
    {
        return
        {
            "image-size", "the image holds a disk of " + Text::bytesIec(double(size.disk)) + ", so " +
                              std::to_string(gib) + " GiB is too small"
        };
    }

    const std::int64_t free = Fs::freeBytes(Fs::utf8(Fs::path(target).parent_path())),
                       needed = size.file + VmSnapshots::kReserveBytes;
    if (free >= 0 && free < needed)
    {
        return
        {
            "disk-space", "it needs " + Text::bytesIec(double(needed)) + " and there is " +
                              Text::bytesIec(double(free)) + " free"
        };
    }

    Problem p;

    if (const auto o = m_exec(m_qemuImg, { "create", "-q", "-f", targetFormat, target, std::to_string(gib) + "G" });
        !o.ok())
    {
        p = { "tool", failed("create", o, file, target) };
    }

    if (p.code.empty())
    {
        if (const auto o = m_exec(
                m_qemuImg, { "convert", "-n", "--target-is-zero", "-f", format, "-O", targetFormat, file, target });
            !o.ok())
        {
            p = { "tool", failed("convert", o, file, target) };
        }
    }

    if (!p.code.empty())
    {
        Fs::remove(target);
    }

    return p;
}

} // namespace updraft::agent
