// +--------------------------------------------------------------------------------------------------+
// | File:        MemorySink.h                                                                        |
// | Description: Keeps what is unpacked from a StuffIt archive in memory, with a disk that can fill  |
// |              up.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/StuffIt.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace updraft::test
{

class MemorySink : public legacy::StuffIt::Sink
{
public:
    using Entry = legacy::StuffIt::Entry;
    using Fork = legacy::StuffIt::Fork;

    static std::string pathOf(const Entry& e)
    {
        std::string text;

        for (const std::string& n : e.path)
        {
            text += (text.empty() ? "" : ":") + n;
        }

        return text;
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

} // namespace updraft::test
