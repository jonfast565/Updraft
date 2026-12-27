// +--------------------------------------------------------------------------------------------------+
// | File:        MacProgram.h                                                                        |
// | Description: Mac programs that are nothing but a header.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Mac programs that are nothing but a header.
class MacProgram
{
public:
    static std::string number(std::uint64_t v, int size, bool big = false)
    {
        std::string text;

        for (int i = 0; i < size; ++i)
        {
            text += char((v >> (8 * (big ? size - 1 - i : i))) & 0xff);
        }

        return text;
    }

    // A Mac program that is nothing but its header and the libraries it loads.
    static std::string program(const std::vector<std::string>& libraries, std::uint32_t kind = 0xc)
    {
        std::string commands;

        for (std::string name : libraries)
        {
            name.resize((name.size() + 8) / 8 * 8, '\0');
            commands += number(kind, 4) + number(24 + name.size(), 4) + number(24, 4) + std::string(12, '\0') + name;
        }

        return number(0xfeedfacf, 4) + number(0x0100000c, 4) + number(0, 4) + number(2, 4) +
               number(libraries.size(), 4) + number(commands.size(), 4) + number(0, 8) + commands;
    }

    static std::string fat(const std::vector<std::string>& programs)
    {
        std::string head = number(0xcafebabe, 4, true) + number(programs.size(), 4, true);
        std::string body;

        const std::size_t start = 8 + 20 * programs.size();
        for (const std::string& p : programs)
        {
            head += number(0, 8) + number(start + body.size(), 4, true) + number(p.size(), 4, true) + number(0, 4);
            body += p;
        }

        return head + body;
    }
};
