// +--------------------------------------------------------------------------------------------------+
// | File:        SitBuilder.h                                                                        |
// | Description: Builds StuffIt archives byte by byte, with folders and entries packed by any        |
// |              method.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/StuffIt.h"

#include <cstdint>
#include <string>

// Archives in memory: the older StuffIt layout, written by the test, and a sink that keeps what is unpacked.
namespace updraft::test
{

class SitBuilder
{
public:
    static std::uint16_t crc(const std::string& s) // CRC-16/ARC, bit by bit
    {
        unsigned c = 0;

        for (const char ch : s)
        {
            c ^= static_cast<unsigned char>(ch);

            for (int i = 0; i < 8; ++i)
            {
                c = c & 1 ? c >> 1 ^ 0xa001 : c >> 1;
            }
        }

        return std::uint16_t(c);
    }

    SitBuilder& folder(const std::string& name) { return header(32, 32, name, {}, {}, {}, {}); }

    SitBuilder& end() { return header(33, 33, {}, {}, {}, {}, {}); }

    // `packed` is what `data` looks like packed with `method`
    SitBuilder& file(const std::string& name, int method, const std::string& packed, const std::string& data,
                     const std::string& resources = {})
    {
        header(0, method, name, resources, data, resources, packed);
        m_body += resources + packed;
        return *this;
    }

    SitBuilder& file(const std::string& name, const std::string& data) { return file(name, 0, data, data); }

    std::string done(const std::string& magic = "SIT!") const
    {
        return magic + big(1, 2) + big(std::uint32_t(22 + m_body.size()), 4) + "rLau\1" + std::string(7, '\0') + m_body;
    }

private:
    static std::string big(std::uint32_t v, int bytes)
    {
        std::string text;

        for (int i = bytes - 1; i >= 0; --i)
        {
            text += char(v >> (8 * i) & 0xff);
        }

        return text;
    }

    SitBuilder& header(int resourceMethod, int dataMethod, const std::string& name, const std::string& resources,
                       const std::string& data, const std::string& packedResources, const std::string& packedData)
    {
        std::string text{ char(resourceMethod), char(dataMethod), char(name.size()) };
        text += (name + std::string(63, '\0')).substr(0, 63) + "APPLUpTs" + big(0x2000, 2) + big(1, 4) +
                big(3000000000u, 4);

        for (const std::string* s : { &resources, &data, &packedResources, &packedData })
        {
            text += big(std::uint32_t(s->size()), 4);
        }

        text += big(crc(resources), 2) + big(crc(data), 2) + std::string(6, '\0');
        m_body += text + big(crc(text), 2);
        return *this;
    }

    std::string m_body;
};

} // namespace updraft::test
