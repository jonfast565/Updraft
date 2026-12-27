#include "updraft/boot_net/MachO.h"

#include "Bytes.h"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace updraft::boot_net
{

namespace
{

constexpr std::uint32_t kFat = 0xcafebabe;
constexpr std::uint32_t kFat64 = 0xcafebabf;
constexpr std::uint32_t kThin = 0xfeedfacf;
constexpr std::uint32_t kMaxArchitectures = 16;
constexpr std::uint32_t kMaxCommands = 4096;
constexpr std::size_t kHeader = 32; // mach_header_64
// load, weak, re-exported, lazy and upward libraries; the loader itself; an environment for the loader, taken as a
// library with no good name
constexpr std::uint32_t kLoads[] = { 0xc, 0x80000018, 0x8000001f, 0x20, 0x80000023, 0xe, 0x27 };

}

// The name a load command carries: from its offset to the first zero byte.
bool MachO::nameIn(std::string_view command, std::string* out)
{
    Bytes text(command);
    const std::uint32_t offset = text.little(8);

    if (!text.ok || offset < 12 || offset >= command.size())
    {
        return false;
    }

    const std::string_view rest = command.substr(offset);
    const std::size_t end = rest.find('\0');

    if (end == std::string_view::npos || end == 0)
    {
        return false;
    }

    *out = std::string(rest.substr(0, end));
    return true;
}

bool MachO::readThin(std::string_view program, std::vector<std::string>* out)
{
    Bytes currentText(program);
    const std::uint32_t magic = currentText.little(0);
    const std::uint32_t count = currentText.little(16);
    std::string_view commands = currentText.piece(kHeader, currentText.little(20));

    if (!currentText.ok || magic != kThin || count > kMaxCommands)
    {
        return false;
    }

    for (std::uint32_t i = 0; i < count; ++i)
    {
        Bytes text(commands);
        const std::uint32_t kind = text.little(0);
        const std::uint32_t size = text.little(4);
        const std::string_view command = text.piece(0, size);

        if (!text.ok || size < 8)
        {
            return false;
        }

        if (std::find(std::begin(kLoads), std::end(kLoads), kind) != std::end(kLoads))
        {
            std::string name;

            if (!nameIn(command, &name))
            {
                return false;
            }

            out->push_back(std::move(name));
        }

        commands.remove_prefix(size);
    }

    return true;
}

bool MachO::readFat(std::string_view program, bool wide, std::vector<std::string>* out)
{
    Bytes text(program);
    const std::uint32_t count = text.big(4);

    if (!text.ok || count == 0 || count > kMaxArchitectures)
    {
        return false;
    }

    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::size_t at = 8 + i * (wide ? 32 : 20);
        const std::uint64_t offset = text.number(at + 8, wide ? 8 : 4, true);
        const std::uint64_t size = text.number(at + (wide ? 16 : 12), wide ? 8 : 4, true);
        const std::string_view one = text.piece(offset, size);
        if (!text.ok || !readThin(one, out))
        {
            return false;
        }
    }

    return true;
}

bool MachO::systems(const std::string& library)
{
    const bool there = library.starts_with("/usr/lib/") || library.starts_with("/System/Library/");
    return there && library.find("/../") == std::string::npos;
}

std::optional<std::vector<std::string>> MachO::libraries(std::string_view program)
{
    std::vector<std::string> out;

    Bytes text(program);
    const std::uint32_t magic = text.big(0);
    const bool fat = magic == kFat || magic == kFat64;
    if (!(fat ? readFat(program, magic == kFat64, &out) : readThin(program, &out)))
    {
        return std::nullopt;
    }

    return out;
}

std::string MachO::foreign(std::string_view program)
{
    const auto all = libraries(program);

    if (!all)
    {
        return "it is no 64-bit Mac program";
    }

    const auto bad = std::ranges::find_if_not(*all, systems);
    return bad == all->end() ? std::string() : "it loads " + *bad + ", which is not the system's";
}

} // namespace updraft::boot_net
