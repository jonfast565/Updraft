#include "updraft/boot_net/MachO.h"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace updraft::boot_net
{

namespace
{

constexpr std::uint32_t kFat = 0xcafebabe, kFat64 = 0xcafebabf, kThin = 0xfeedfacf;
constexpr std::uint32_t kMaxArchitectures = 16, kMaxCommands = 4096;
constexpr std::size_t kHeader = 32; // mach_header_64
// load, weak, re-exported, lazy and upward libraries; the loader itself; an environment for the loader, taken as a library with no good name
constexpr std::uint32_t kLoads[] = { 0xc, 0x80000018, 0x8000001f, 0x20, 0x80000023, 0xe, 0x27 };

// Numbers out of bytes nobody has checked: past the end, `ok` goes false and stays so.
class Bytes
{
public:
    explicit Bytes(std::string_view data)
        : m_data(data)
    {}

    std::uint64_t number(std::size_t at, int size, bool big)
    {
        if (at > m_data.size() || m_data.size() - at < std::size_t(size))
        {
            ok = false;
            return 0;
        }

        std::uint64_t out = 0;

        for (int i = 0; i < size; ++i)
        {
            out = (out << 8) | static_cast<unsigned char>(m_data[at + std::size_t(big ? i : size - 1 - i)]);
        }

        return out;
    }

    std::uint32_t little(std::size_t at) { return std::uint32_t(number(at, 4, false)); }

    std::uint32_t big(std::size_t at) { return std::uint32_t(number(at, 4, true)); }

    std::string_view piece(std::uint64_t at, std::uint64_t size)
    {
        if (at > m_data.size() || size > m_data.size() - at)
        {
            ok = false;
            return {};
        }

        return m_data.substr(std::size_t(at), std::size_t(size));
    }

    bool ok = true;

private:
    std::string_view m_data;
};

// The name a load command carries: from its offset to the first zero byte.
bool nameIn(std::string_view command, std::string* out)
{
    Bytes b(command);
    const std::uint32_t offset = b.little(8);

    if (!b.ok || offset < 12 || offset >= command.size())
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

bool readThin(std::string_view program, std::vector<std::string>* out)
{
    Bytes b(program);
    const std::uint32_t magic = b.little(0), count = b.little(16);
    std::string_view commands = b.piece(kHeader, b.little(20));

    if (!b.ok || magic != kThin || count > kMaxCommands)
    {
        return false;
    }

    for (std::uint32_t i = 0; i < count; ++i)
    {
        Bytes c(commands);
        const std::uint32_t kind = c.little(0), size = c.little(4);
        const std::string_view command = c.piece(0, size);

        if (!c.ok || size < 8)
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

bool readFat(std::string_view program, bool wide, std::vector<std::string>* out)
{
    Bytes b(program);
    const std::uint32_t count = b.big(4);

    if (!b.ok || count == 0 || count > kMaxArchitectures)
    {
        return false;
    }

    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::size_t at = 8 + i * (wide ? 32 : 20);
        const std::uint64_t offset = b.number(at + 8, wide ? 8 : 4, true),
                            size = b.number(at + (wide ? 16 : 12), wide ? 8 : 4, true);
        const std::string_view one = b.piece(offset, size);
        if (!b.ok || !readThin(one, out))
        {
            return false;
        }
    }

    return true;
}

bool systems(const std::string& library)
{
    const bool there = library.starts_with("/usr/lib/") || library.starts_with("/System/Library/");
    return there && library.find("/../") == std::string::npos;
}

} // namespace

std::optional<std::vector<std::string>> MachO::libraries(std::string_view program)
{
    std::vector<std::string> out;

    Bytes b(program);
    const std::uint32_t magic = b.big(0);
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

    const auto bad = std::find_if_not(all->begin(), all->end(), systems);
    return bad == all->end() ? std::string() : "it loads " + *bad + ", which is not the system's";
}

} // namespace updraft::boot_net
