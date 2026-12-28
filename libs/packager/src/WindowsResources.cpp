#include "WindowsResources.h"

namespace updraft::packager
{

namespace
{

constexpr std::uint64_t kNowhere = std::uint64_t(1) << 60;
constexpr std::uint32_t kFolder = 0x80000000u;
constexpr std::uint32_t kMostEntries = 4096;

}

WindowsResources::WindowsResources(std::string_view file, std::uint64_t optionalHeader, std::uint64_t sections,
                                   std::uint32_t count)
    : m_file(file),
      m_sections(sections),
      m_root(kNowhere),
      m_count(count)
{
    const bool wide = m_file.u16(optionalHeader) == 0x20bu;
    const std::uint64_t folders = optionalHeader + (wide ? 112 : 96);

    if (m_file.u32(folders - 4).value_or(0) < 3)
    {
        return;
    }

    if (const auto resources = m_file.u32(folders + 2 * 8); resources && *resources != 0)
    {
        m_root = placeOf(*resources);
    }
}

std::optional<WindowsResources> WindowsResources::of(std::string_view program)
{
    const Bytes text(program);
    const auto header = program.starts_with("MZ") ? text.u32(0x3c) : std::nullopt;

    if (!header || !text.has(*header, std::string_view("PE\0\0", 4)))
    {
        return std::nullopt;
    }

    const std::uint64_t coff = std::uint64_t(*header) + 4;
    const std::uint64_t optional = coff + 20;
    const auto sections = text.u16(coff + 2);
    const auto optionalSize = text.u16(coff + 16);

    return sections && optionalSize
               ? std::optional(WindowsResources(program, optional, optional + *optionalSize, *sections))
               : std::nullopt;
}

std::uint64_t WindowsResources::placeOf(std::uint32_t address) const
{
    for (std::uint32_t i = 0; i < m_count; ++i)
    {
        const std::uint64_t s = m_sections + std::uint64_t(i) * 40;
        const auto size = m_file.u32(s + 16);
        const auto start = m_file.u32(s + 12);
        const auto place = m_file.u32(s + 20);

        if (!size || !start || !place)
        {
            return kNowhere;
        }

        if (address >= *start && address - *start < *size)
        {
            return std::uint64_t(*place) + (address - *start);
        }
    }

    return kNowhere;
}

std::optional<std::uint32_t> WindowsResources::entryOf(std::uint64_t folder, std::uint32_t entries,
                                                       std::optional<std::uint32_t> wanted) const
{
    for (std::uint32_t i = 0; i < entries && i < kMostEntries; ++i)
    {
        const std::uint64_t entry = folder + 16 + std::uint64_t(i) * 8;
        const auto place = !wanted || m_file.u32(entry) == *wanted ? m_file.u32(entry + 4) : std::nullopt;
        if (place)
        {
            return place;
        }
    }

    return std::nullopt;
}

std::string_view WindowsResources::block(std::uint32_t kind, std::optional<std::uint32_t> name) const
{
    std::uint64_t folder = m_root;

    for (int depth = 0; depth < 3; ++depth)
    {
        const std::uint32_t entries = m_file.u16(folder + 12).value_or(0) + m_file.u16(folder + 14).value_or(0);
        const auto wanted = depth == 0 ? std::optional(kind) : depth == 1 ? name : std::nullopt;
        const auto next = entryOf(folder, entries, wanted);

        if (!next || ((*next & kFolder) != 0) != (depth < 2))
        {
            return {};
        }

        folder = m_root + (*next & ~kFolder);
    }

    const auto address = m_file.u32(folder);
    const auto size = m_file.u32(folder + 4);

    return address && size && *size <= (1u << 20) ? m_file.part(placeOf(*address), *size) : std::string_view();
}

} // namespace updraft::packager
