// +--------------------------------------------------------------------------------------------------+
// | File:        Decode.h                                                                            |
// | Description: Reads one terminal message from its bytes, accepting nothing left over and no       |
// |              screen size out of bounds.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed/ByteReader.h"
#include "updraft/terminal/Messages.h"
#include "updraft/terminal/Wire.h"

namespace updraft::terminal
{

class Decode
{
    using M = Messages;

public:
    explicit Decode(std::string_view bytes)
        : m_r(bytes)
    {}

    std::optional<Wire::Any> message()
    {
        Wire::Any any = body(m_r.num<std::uint8_t>());

        return m_r.done() ? std::optional(std::move(any)) : std::nullopt;
    }

private:
    template <class T>
    T sized()
    {
        T m;
        m.cols = m_r.num<std::uint16_t>();
        m.rows = m_r.num<std::uint16_t>();

        m_r.check(Wire::validSize(m.cols, m.rows));
        return m;
    }

    std::string data()
    {
        std::string text(m_r.rest());

        m_r.check(!text.empty() && text.size() <= M::kChunk);
        return text;
    }

    Wire::Any body(std::uint8_t kind);

    M::Welcome welcome()
    {
        M::Welcome currentWelcome;
        currentWelcome.seconds = m_r.num<std::uint32_t>();
        currentWelcome.account = m_r.text(256);
        currentWelcome.shell = m_r.text(1024);

        return currentWelcome;
    }

    sealed::ByteReader m_r;
};

} // namespace updraft::terminal
