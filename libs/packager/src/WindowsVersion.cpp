#include "WindowsVersion.h"

#include "updraft/base/Text.h"

#include <optional>

namespace updraft::packager {

using base::Text;

namespace {
constexpr std::uint64_t kNowhere = std::uint64_t(1) << 60;
constexpr std::uint32_t kVersionType = 16, kFolder = 0x80000000u, kMostEntries = 4096;
}

WindowsVersion WindowsVersion::read(std::string_view file, std::uint64_t optionalHeader, std::uint64_t sections, std::uint32_t count)
{
    WindowsVersion v(file, sections, count);
    const bool wide = v.m_file.u16(optionalHeader) == 0x20bu;
    const std::uint64_t folders = optionalHeader + (wide ? 112 : 96);
    if (v.m_file.u32(folders - 4).value_or(0) < 3) return v;
    if (const auto resources = v.m_file.u32(folders + 2 * 8); resources && *resources != 0) v.parse(v.block(*resources));
    return v;
}

std::uint64_t WindowsVersion::placeOf(std::uint32_t address) const
{
    for (std::uint32_t i = 0; i < m_count; ++i) {
        const std::uint64_t s = m_sections + std::uint64_t(i) * 40;
        const auto size = m_file.u32(s + 16), start = m_file.u32(s + 12), place = m_file.u32(s + 20);
        if (!size || !start || !place) return kNowhere;
        if (address >= *start && address - *start < *size) return std::uint64_t(*place) + (address - *start);
    }
    return kNowhere;
}

// Resources are folders three deep: type, name, language.
std::string_view WindowsVersion::block(std::uint32_t resources) const
{
    const std::uint64_t root = placeOf(resources);
    std::uint64_t folder = root;
    for (int depth = 0; depth < 3; ++depth) {
        const std::uint32_t entries = m_file.u16(folder + 12).value_or(0) + m_file.u16(folder + 14).value_or(0);
        std::optional<std::uint32_t> next;
        for (std::uint32_t i = 0; i < entries && i < kMostEntries && !next; ++i) {
            const std::uint64_t entry = folder + 16 + std::uint64_t(i) * 8;
            if (depth > 0 || m_file.u32(entry) == kVersionType) next = m_file.u32(entry + 4);
        }
        if (!next || ((*next & kFolder) != 0) != (depth < 2)) return {};
        folder = root + (*next & ~kFolder);
    }
    const auto address = m_file.u32(folder), size = m_file.u32(folder + 4);
    return address && size && *size <= (1u << 20) ? m_file.part(placeOf(*address), *size) : std::string_view();
}

void WindowsVersion::parse(std::string_view block)
{
    if (block.empty()) return;
    name = text(block, u"ProductName");
    company = text(block, u"CompanyName");
    version = text(block, u"ProductVersion");
    if (!version.empty()) return;
    const std::size_t fixed = block.find("\xBD\x04\xEF\xFE");
    if (fixed == std::string_view::npos) return;
    const Bytes b(block);
    const auto high = b.u32(fixed + 16), low = b.u32(fixed + 20);
    if (!high || !low) return;
    version = std::to_string(*high >> 16) + "." + std::to_string(*high & 0xffff) + "." + std::to_string(*low >> 16) + "." + std::to_string(*low & 0xffff);
}

// Each text is its key, a zero, padding to four bytes and the value, a zero again.
std::string WindowsVersion::text(std::string_view block, std::u16string_view key)
{
    std::string wanted;
    for (const char16_t c : key) wanted.append({char(c & 0xff), char(c >> 8)});
    wanted.append(2, '\0');
    std::size_t at = block.find(wanted);
    if (at == std::string_view::npos) return {};
    at = (at + wanted.size() + 3) & ~std::size_t(3);
    const Bytes b(block);
    std::u16string value;
    for (auto c = b.u16(at); c && *c != 0 && value.size() < 200; c = b.u16(at += 2)) value += char16_t(*c);
    return Text::trimmedUnicode(Text::fromUtf16(value));
}

} // namespace updraft::packager
