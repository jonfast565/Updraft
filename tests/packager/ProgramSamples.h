// +--------------------------------------------------------------------------------------------------+
// | File:        ProgramSamples.h                                                                    |
// | Description: Program files made up byte by byte, with just enough of each for its header to be   |
// |              read.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Program files made up byte by byte: enough of each for its header to be read.

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class ProgramSamples
{
public:
    struct About
    {
        std::string name;
        std::string version;
        std::string company;
    };

    // A Windows program with version information in its resources, as linkers lay it out.
    static std::string windows(std::uint16_t machine, std::uint16_t shows, const About& about,
                               std::string_view more = {})
    {
        const std::string info = versionInfo(about);
        std::string resources;

        for (int depth = 0; depth < 3; ++depth)
        {
            // type 16, name 1, language 1033
            resources += std::string(12, '\0') + n16(0) + n16(1);
            resources += n32(depth == 0   ? 16
                             : depth == 1 ? 1
                                          : 1033) +
                         n32((depth < 2 ? 0x80000000u : 0u) | std::uint32_t((depth + 1) * 24));
        }

        resources += n32(kAddress + 88) + n32(std::uint32_t(info.size())) + n32(0) + n32(0) + info;
        return program(machine, shows, resources) + std::string(more);
    }

    // One with a picture of its own: number 7, named in a group.
    static std::string withIcon(const std::string& picture, std::uint8_t side, std::uint16_t bits)
    {
        const std::string group = n16(0) + n16(1) + n16(1) + std::string{ char(side), char(side), 0, 0 } + n16(1) +
                                  n16(bits) + n32(std::uint32_t(picture.size())) + n16(7);

        const auto folder = [](std::vector<std::pair<std::uint32_t, std::uint32_t>> entries)
        {
            std::string text = std::string(12, '\0') + n16(0) + n16(std::uint16_t(entries.size()));

            for (const auto& [id, to] : entries)
            {
                text += n32(id) + n32(to);
            }

            return text;
        };

        constexpr std::uint32_t kFolder = 0x80000000u;
        std::string text = folder({ { 3, kFolder | 32 }, { 14, kFolder | 80 } }) + folder({ { 7, kFolder | 56 } }) +
                           folder({ { 1033, 128 } }) + folder({ { 1, kFolder | 104 } }) + folder({ { 1033, 144 } });
        text += n32(kAddress + 160) + n32(std::uint32_t(picture.size())) + std::string(8, '\0');
        text += n32(kAddress + 160 + std::uint32_t(picture.size())) + n32(std::uint32_t(group.size())) +
                std::string(8, '\0');

        return program(0x8664, 2, text + picture + group);
    }

    static std::string program(std::uint16_t machine, std::uint16_t shows, const std::string& resources)
    {
        const bool wide = machine != 0x14c;
        std::string optional = n16(wide ? 0x20b : 0x10b) + std::string(66, '\0') + n16(shows) +
                               std::string(wide ? 38 : 22, '\0') + n32(16);

        for (int i = 0; i < 16; ++i)
        {
            optional += i == 2 ? n32(kAddress) + n32(std::uint32_t(resources.size())) : std::string(8, '\0');
        }

        std::string text = "MZ" + std::string(58, '\0') + n32(64) + std::string("PE\0\0", 4);
        text += n16(machine) + n16(1) + std::string(12, '\0') + n16(std::uint16_t(optional.size())) + n16(0x0102) +
                optional;
        text += std::string(".rsrc\0\0\0", 8) + n32(std::uint32_t(resources.size())) + n32(kAddress) +
                n32(std::uint32_t(resources.size())) + n32(kPlace) + std::string(16, '\0');

        text.resize(kPlace, '\0');
        return text + resources;
    }

    static std::string linux(std::uint16_t machine, bool program, bool appImage = false)
    {
        std::string text = std::string("\x7f"
                                       "ELF\x02\x01\x01\0",
                                       8) +
                           (appImage ? std::string("AI\x02", 3) : std::string(3, '\0')) + std::string(5, '\0');
        text += n16(3) + n16(machine) + n32(1) + std::string(8, '\0') + n32(64) + n32(0) + std::string(8, '\0') +
                n32(0) + n16(64) + n16(56) + n16(1) + std::string(6, '\0');

        return text + n32(program ? 3 : 1) + std::string(52, '\0');
    }

    static std::string n16(std::uint16_t n) { return { char(n & 0xff), char(n >> 8) }; }

    static std::string n32(std::uint32_t n) { return n16(std::uint16_t(n & 0xffff)) + n16(std::uint16_t(n >> 16)); }

private:
    static constexpr std::uint32_t kAddress = 0x4000;
    static constexpr std::uint32_t kPlace = 0x400;

    static std::string wide(const std::string& ascii)
    {
        std::string text;

        for (const char c : ascii + std::string(1, '\0'))
        {
            text += std::string{ c, '\0' };
        }

        return text;
    }

    static void pad(std::string* s)
    {
        while (s->size() % 4)
        {
            *s += '\0';
        }
    }

    static std::string versionInfo(const About& about)
    {
        std::string text = n16(0) + n16(52) + n16(0) + wide("VS_VERSION_INFO");

        pad(&text);
        text += n32(0xFEEF04BD) + n32(0x10000) + std::string(8, '\0') + n32(0x00050006) + n32(0x00070008) +
                std::string(28, '\0');

        for (const auto& [key, value] : std::vector<std::pair<std::string, std::string>>
        {
            { "CompanyName", about.company },
            { "ProductName", about.name },
            { "ProductVersion", about.version }
        })
        {
            if (value.empty())
            {
                continue;
            }

            pad(&text);
            text += n16(0) + n16(std::uint16_t(value.size() + 1)) + n16(1) + wide(key);
            pad(&text);
            text += wide(value);
        }

        return text;
    }
};
