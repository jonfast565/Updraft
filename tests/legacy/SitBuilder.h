#pragma once
// Archives in memory: the older StuffIt layout, written by the test, and a sink that keeps what is unpacked.
#include "updraft/legacy/StuffIt.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace updraft::test
{

class MemoryStream : public legacy::Stream
{
public:
    explicit MemoryStream(std::string bytes)
        : m_bytes(std::move(bytes))
    {}

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        const std::size_t n = std::min({ max, m_bytes.size() - m_at, std::size_t(1000) }); // never all at once
        std::copy_n(m_bytes.data() + m_at, n, to);
        m_at += n;
        return std::ptrdiff_t(n);
    }

    bool write(const char*, std::size_t) override { return false; }

    bool finish() override { return true; }

private:
    std::string m_bytes;
    std::size_t m_at = 0;
};

class MemorySink : public legacy::StuffIt::Sink
{
public:
    using Entry = legacy::StuffIt::Entry;
    using Fork = legacy::StuffIt::Fork;

    static std::string pathOf(const Entry& e)
    {
        std::string p;

        for (const std::string& n : e.path)
        {
            p += (p.empty() ? "" : ":") + n;
        }

        return p;
    }

    std::string begin(const Entry& e) override
    {
        entries[pathOf(e)] = e;
        return refuse;
    }

    std::unique_ptr<legacy::Stream> fork(const Entry& e, Fork which) override
    {
        return std::make_unique<Into>(forks[pathOf(e) + (which == Fork::Data ? "" : "/rsrc")], room);
    }

    std::string end(const Entry& e) override
    {
        ended.push_back(pathOf(e));
        return {};
    }

    std::map<std::string, Entry> entries;
    std::map<std::string, std::string> forks;
    std::vector<std::string> ended;
    std::string refuse;
    std::size_t room = 1 << 26; // then the disk is full

private:
    class Into : public legacy::Stream
    {
    public:
        Into(std::string& to, std::size_t& room)
            : m_to(to),
              m_room(room)
        {}

        std::ptrdiff_t read(char*, std::size_t) override { return -1; }

        bool write(const char* from, std::size_t n) override
        {
            if (n > m_room)
            {
                return false;
            }

            m_room -= n;
            m_to.append(from, n);
            return true;
        }

        bool finish() override { return true; }

    private:
        std::string& m_to;
        std::size_t& m_room;
    };
};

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
        std::string s;

        for (int i = bytes - 1; i >= 0; --i)
        {
            s += char(v >> (8 * i) & 0xff);
        }

        return s;
    }

    SitBuilder& header(int resourceMethod, int dataMethod, const std::string& name, const std::string& resources,
                       const std::string& data, const std::string& packedResources, const std::string& packedData)
    {
        std::string h{ char(resourceMethod), char(dataMethod), char(name.size()) };
        h += (name + std::string(63, '\0')).substr(0, 63) + "APPLUpTs" + big(0x2000, 2) + big(1, 4) +
             big(3000000000u, 4);

        for (const std::string* s : { &resources, &data, &packedResources, &packedData })
        {
            h += big(std::uint32_t(s->size()), 4);
        }

        h += big(crc(resources), 2) + big(crc(data), 2) + std::string(6, '\0');
        m_body += h + big(crc(h), 2);
        return *this;
    }

    std::string m_body;
};

} // namespace updraft::test
