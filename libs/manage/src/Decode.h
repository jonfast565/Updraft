// +--------------------------------------------------------------------------------------------------+
// | File:        Decode.h                                                                            |
// | Description: Reads management messages from bytes, checking every size and refusing control      |
// |              characters.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Limits.h"
#include "updraft/manage/Messages.h"
#include "updraft/manage/Wire.h"
#include "updraft/sealed/ByteReader.h"

namespace updraft::manage
{

class Decode
{
    using M = Messages;

public:
    explicit Decode(std::string_view bytes)
        : m_r(bytes)
    {}

    std::optional<Wire::Any> message();

private:
    std::uint32_t id() { return m_r.num<std::uint32_t>(); }

    std::uint64_t big() { return m_r.num<std::uint64_t>(); }

    template <class T>
    T pick(int most)
    {
        return T(m_r.u8(most));
    }

    LogLevel level() { return pick<LogLevel>(int(LogLevel::Debug)); }

    // Nothing one side sends holds a line break or a control character: it is shown as it is.
    std::string text(std::size_t most)
    {
        std::string currentText = m_r.text(most);

        m_r.check(Limits::cut(currentText, most) == currentText);
        return currentText;
    }

    void read(Service* s);

    void read(Process* p);

    void read(LogLine* l)
    {
        l->ms = std::int64_t(big());
        l->level = level();
        l->source = text(Limits::kName);
        l->text = text(Limits::kText);
    }

    void read(std::string* s) { *s = text(Limits::kName); }

    template <class T>
    std::vector<T> rows()
    {
        const std::size_t n = m_r.num<std::uint16_t>();

        m_r.check(n <= M::kRows);

        std::vector<T> out;

        for (std::size_t i = 0; i < n && m_r.more(); ++i)
        {
            read(&out.emplace_back());
        }

        m_r.check(out.size() == n);
        return out;
    }

    Wire::Any ready() { return M::Ready{}; }

    Wire::Any ping()
    {
        return M::Ping
        {
            big()
        };
    }

    Wire::Any list();

    Wire::Any act();

    Wire::Any end();

    Wire::Any readLog();

    Wire::Any stopLog() { return M::StopLog{}; }

    Wire::Any ack()
    {
        return M::Ack
        {
            big()
        };
    }

    Wire::Any welcome()
    {
        M::Welcome currentWelcome;
        currentWelcome.seconds = id();
        currentWelcome.control = m_r.flag();
        currentWelcome.system = text(Limits::kCode);

        return currentWelcome;
    }

    Wire::Any services();

    Wire::Any processes();

    Wire::Any sources();

    Wire::Any lines()
    {
        M::Lines currentLines;
        currentLines.id = id();
        currentLines.left = id();
        currentLines.items = rows<LogLine>();

        return currentLines;
    }

    Wire::Any done();

    Wire::Any pong()
    {
        return M::Pong
        {
            big()
        };
    }

    Wire::Any bye()
    {
        return M::Bye
        {
            text(64)
        };
    }

    Wire::Any progress();

    Wire::Any finishLog()
    {
        return M::FinishLog
        {
            id()
        };
    }

    sealed::ByteReader m_r;
};

} // namespace updraft::manage
