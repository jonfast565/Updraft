// +--------------------------------------------------------------------------------------------------+
// | File:        Decode.h                                                                            |
// | Description: Reads one message, or nothing when anything in it is not as it has to be.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Wire.h"
#include "updraft/sealed/ByteReader.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::files
{

// Reads one message, or nothing when anything in it is not as it has to be.
class Decode
{
public:
    explicit Decode(std::string_view bytes)
        : m_r(bytes)
    {}

    std::optional<Wire::Any> message();

private:
    using M = Messages;

    template <std::size_t... I>
    static std::optional<Wire::Any> made(std::size_t index, std::index_sequence<I...>);

    void read(M::Ready*) {}

    void read(M::Ping* m) { m->stamp = big(); }

    void read(M::Page* m);
    void read(M::There* m);
    void read(M::Measure* m);
    void read(M::Inspect* m);
    void read(M::Peek* m);
    void read(M::Find* m);
    void read(M::Add* m);
    void read(M::Alter* m);
    void read(M::Welcome* m);
    void read(M::Paged* m);
    void read(M::Present* m);
    void read(M::Measured* m);
    void read(M::Inspected* m);
    void read(M::Part* m);
    void read(M::Found* m);
    void read(M::Done* m);
    void read(M::Rows* m);

    void read(M::Pong* m) { m->stamp = big(); }

    void read(M::Want* m) { m->op = big(); }

    void read(M::Offer* m);
    void read(M::Go* m);
    void read(M::Bytes* m);
    void read(M::Took* m);

    void read(M::Stop* m) { m->op = big(); }

    void read(M::Ack* m) { m->total = big(); }

    void read(M::Bye* m) { m->reason = plain(64); }

    void read(Entry* e);
    void read(Listed* l);
    void read(Item* item);

    std::uint32_t id() { return m_r.num<std::uint32_t>(); }

    std::uint64_t big() { return m_r.num<std::uint64_t>(); }

    std::int64_t time();
    std::string plain(std::size_t most); // nothing in it that can't be shown
    std::vector<std::string> paths();

    template <class T>
    std::vector<T> rows()
    {
        const std::size_t n = m_r.num<std::uint16_t>();
        std::vector<T> out;

        m_r.check(n <= M::kRows);

        for (std::size_t i = 0; i < n && m_r.more(); ++i)
        {
            read(&out.emplace_back());
        }

        m_r.check(out.size() == n);
        return out;
    }

    sealed::ByteReader m_r;
};

} // namespace updraft::files
