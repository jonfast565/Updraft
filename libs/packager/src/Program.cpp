#include "updraft/packager/Program.h"

#include "Bytes.h"
#include "WindowsVersion.h"

#include "updraft/base/MappedFile.h"

#include <algorithm>
#include <cstdint>
#include <map>

namespace updraft::packager
{

// The processors this knows, by the number each format uses for them.
std::string Program::archOf(const std::map<std::uint32_t, std::string>& known, std::optional<std::uint32_t> number)
{
    const auto it = number ? known.find(*number) : known.end();

    return it == known.end() ? std::string() : it->second;
}

std::optional<Program> Program::read(const std::string& path)
{
    base::MappedFile file;

    return file.open(path) ? parse(file.data()) : std::nullopt;
}

std::optional<Program> Program::parse(std::string_view file)
{
    if (file.starts_with("MZ"))
    {
        return windows(file);
    }

    if (file.starts_with("\x7f"
                         "ELF"))
    {
        return linux(file);
    }

    return mac(file);
}

bool Program::runsOn(std::string_view arch) const
{
    return std::ranges::find(archs, arch) != archs.end();
}

std::optional<Program> Program::windows(std::string_view file)
{
    static const std::map<std::uint32_t, std::string> archs =
    {
        {
            0x14c,
            "x86"
        },
        {
            0x8664,
            "x64"
        },
        {
            0xaa64,
            "arm64"
        }
    };

    constexpr std::uint32_t kLibrary = 0x2000;
    constexpr std::uint32_t kWindowed = 2;
    const Bytes text(file);
    const auto header = text.u32(0x3c);

    if (!header || !text.has(*header, std::string_view("PE\0\0", 4)))
    {
        return std::nullopt;
    }

    const std::uint64_t coff = std::uint64_t(*header) + 4;
    const std::uint64_t optional = coff + 20;
    const auto sections = text.u16(coff + 2);
    const auto optionalSize = text.u16(coff + 16);
    const auto kind = text.u16(coff + 18);
    const auto shows = text.u16(optional + 68);
    const std::string arch = archOf(archs, text.u16(coff));

    if (arch.empty() || !sections || !optionalSize || !kind || !shows || (*kind & kLibrary))
    {
        return std::nullopt;
    }

    const WindowsVersion version =
        WindowsVersion::read(WindowsResources(file, optional, optional + *optionalSize, *sections));

    return Program{ "windows", { arch }, *shows == kWindowed, version.name, version.version, version.company };
}

std::optional<Program> Program::linux(std::string_view file)
{
    static const std::map<std::uint32_t, std::string> archs =
    {
        {
            3,
            "x86"
        },
        {
            62,
            "x64"
        },
        {
            183,
            "arm64"
        }
    };

    constexpr std::uint32_t kProgram = 2;
    constexpr std::uint32_t kShared = 3;
    constexpr std::uint32_t kInterpreter = 3;

    if (file.size() < 64)
    {
        return std::nullopt;
    }

    const bool wide = file[4] == 2;
    const Bytes text(file, file[5] == 2);
    const std::string arch = archOf(archs, text.u16(18));
    const auto kind = text.u16(16);
    const auto table = text.u32(wide ? 32 : 28);
    const auto size = text.u16(wide ? 54 : 42);
    const auto count = text.u16(wide ? 56 : 44);

    if (arch.empty() || !kind || !table || !size || !count)
    {
        return std::nullopt;
    }

    bool starts = *kind == kProgram;

    for (std::uint32_t i = 0; *kind == kShared && i < *count && !starts; ++i)
    {
        starts = text.u32(std::uint64_t(*table) + std::uint64_t(i) * *size) == kInterpreter; // else a library
    }

    if (!starts)
    {
        return std::nullopt;
    }

    return Program{ "linux", { arch }, text.has(8, std::string_view("AI\x02", 3)), {}, {}, {} };
}

// One program for one processor, or several of those in one file.
std::optional<Program> Program::mac(std::string_view file)
{
    // a Java class starts alike, with a far larger number after it
    constexpr std::uint32_t kSeveral = 0xcafebabe;
    constexpr std::uint32_t kMostArchs = 16;
    const Bytes text(file, true);

    if (text.u32(0) != kSeveral)
    {
        return macPart(file);
    }

    const std::uint32_t count = text.u32(4).value_or(0);
    std::optional<Program> all;

    for (std::uint32_t i = 0; count <= kMostArchs && i < count; ++i)
    {
        const auto place = text.u32(16 + std::uint64_t(i) * 20);
        const auto part = place && *place < file.size() ? macPart(file.substr(*place)) : std::nullopt;

        if (!part)
        {
            continue;
        }

        if (!all)
        {
            all = part;
        }
        else if (!all->runsOn(part->archs.front()))
        {
            all->archs.push_back(part->archs.front());
        }
    }

    return all;
}

std::optional<Program> Program::macPart(std::string_view file)
{
    static const std::map<std::uint32_t, std::string> archs =
    {
        {
            7,
            "x86"
        },
        {
            0x01000007,
            "x64"
        },
        {
            0x0100000c,
            "arm64"
        },
        {
            18,
            "ppc"
        },
        {
            0x01000012,
            "ppc"
        }
    };

    constexpr std::uint32_t kProgram = 2;
    const auto magic = Bytes(file, true).u32(0);
    const bool big = magic == 0xfeedfaceu || magic == 0xfeedfacfu;

    if (!big && magic != 0xcefaedfeu && magic != 0xcffaedfeu)
    {
        return std::nullopt;
    }

    const Bytes text(file, big);
    const std::string arch = archOf(archs, text.u32(4));

    if (arch.empty() || text.u32(12) != kProgram)
    {
        return std::nullopt;
    }

    return Program{ "macos", { arch }, false, {}, {}, {} };
}

} // namespace updraft::packager
