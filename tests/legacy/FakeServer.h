// +--------------------------------------------------------------------------------------------------+
// | File:        FakeServer.h                                                                        |
// | Description: A server that hands out a folder and answers as it is told to.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeMachine.h"

#include <algorithm>
#include <cstring>

using namespace updraft;

// A server that hands out a folder and answers as it is told to.
class FakeServer
{
public:
    explicit FakeServer(std::string root)
        : m_root(std::move(root))
    {}

    void serve(test::FakeMachine& m);

    std::string last;               // who was asked
    std::vector<std::string> asked; // what for, as sent
    bool unreachable = false;
    std::size_t piece = 1000; // bytes that arrive at once
    int secondsPerPiece = 0;
    std::size_t stopAfter = std::size_t(-1);               // the connection breaks off after this many bytes
    std::function<std::string(const std::string&)> change; // the whole answer, on its way out

private:
    class Connection : public legacy::Stream
    {
    public:
        Connection(FakeServer& s, test::FakeMachine& m)
            : m_s(s),
              m_m(m)
        {}

        bool write(const char* from, std::size_t n) override
        {
            m_s.asked.emplace_back(from, n);
            m_answer = m_s.answer(m_s.asked.back());

            if (m_s.change)
            {
                m_answer = m_s.change(m_answer);
            }

            m_at = 0;
            return true;
        }

        std::ptrdiff_t read(char* to, std::size_t max) override
        {
            m_m.uptime += m_s.secondsPerPiece;

            if (m_at >= m_s.stopAfter)
            {
                return -1;
            }

            const std::size_t n = std::min({ max, m_s.piece, m_answer.size() - m_at, m_s.stopAfter - m_at });

            std::memcpy(to, m_answer.data() + m_at, n);
            m_at += n;
            return std::ptrdiff_t(n);
        }

        bool finish() override { return true; }

    private:
        FakeServer& m_s;
        test::FakeMachine& m_m;
        std::string m_answer;
        std::size_t m_at = 0;
    };

    std::string answer(const std::string& request) const;

    std::string m_root;
};
